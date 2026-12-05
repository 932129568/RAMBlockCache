/*
 * RAMBlockCache 同步读分发与完成例程内容回填（332 号架构重构）
 *
 * 设计原则：
 *   1) 读 IRP 绝不返回 STATUS_PENDING（绝不投入 worker 队列），由发起方与下层
 *      完全掌控 IRP 生命周期与 IRP->UserEvent，从根因消除 0x133 / 0xA。
 *   2) 命中路径：在 RbDispatchReadWrite 内通过 rb_read_try_cache（自旋锁 + seq）
 *      就地完成拷贝并同步 IoCompleteRequest。
 *   3) 未命中路径：IoCopyCurrentIrpStackLocationToNext + IoSetCompletionRoutineEx
 *      同步/原样下发；仅在底层成功完成时把数据拷入有上限的非分页缓冲，并由
 *      独立 WorkItem (PASSIVE_LEVEL) 调用 rb_read_commit_gen 写入干净缓存。
 */
#include "rb_common.h"

#define RB_READ_FILL_MAX_LEN   (1u << 20)     /* 单次最大回填 1 MB */
#define RB_READ_FILL_POOL_CAP  (32u << 20)    /* 全局在途回填非分页缓冲预算 32 MB */

typedef struct _RB_READ_FILL_CTX {
    WORK_QUEUE_ITEM WorkItem;
    PRB_DEV_EXT     Ext;
    rb_stream      *Stream;
    rb_u64          Gen;
    LONGLONG        Offset;
    ULONG           Len;
    PVOID           TmpBuf;
} RB_READ_FILL_CTX, *PRB_READ_FILL_CTX;

VOID RbReadFillPoolInit(VOID)
{
    ExInitializeNPagedLookasideList(&g_Rb.ReadFillLa, NULL, NULL, 0,
                                    sizeof(RB_READ_FILL_CTX), RB_POOL_TAG, 0);
    InterlockedExchange(&g_Rb.ReadFillInFlightBytes, 0);
}

VOID RbReadFillPoolDelete(VOID)
{
    ExDeleteNPagedLookasideList(&g_Rb.ReadFillLa);
}

static VOID NTAPI RbReadFillWorker(PVOID p)
{
    PRB_READ_FILL_CTX ctx = (PRB_READ_FILL_CTX)p;
    PRB_DEV_EXT ext = ctx->Ext;

    if (!RbIsDataPathFrozen() &&
        ext->Magic == RB_EXT_MAGIC &&
        ext->IsAttached &&
        ext->Stream == ctx->Stream &&
        !ext->Removed &&
        !rb_stream_view_mutating(ctx->Stream)) {
        rb_read_commit_gen(ctx->Stream, (rb_u64)ctx->Offset,
                           ctx->TmpBuf, (size_t)ctx->Len, ctx->Gen);
    }

    if (ctx->TmpBuf) {
        ExFreePoolWithTag(ctx->TmpBuf, RB_POOL_TAG);
        ctx->TmpBuf = NULL;
    }
    InterlockedAdd(&g_Rb.ReadFillInFlightBytes, -(LONG)ctx->Len);
    RbDerefExt(ext);
    ExFreeToNPagedLookasideList(&g_Rb.ReadFillLa, ctx);
    InterlockedDecrement(&g_Rb.FallbackInFlight);
}

static NTSTATUS NTAPI RbReadFillCompletion(PDEVICE_OBJECT dev, PIRP irp, PVOID c)
{
    PRB_READ_FILL_CTX ctx = (PRB_READ_FILL_CTX)c;
    PRB_DEV_EXT ext = ctx->Ext;
    UNREFERENCED_PARAMETER(dev);

    if (irp->PendingReturned) {
        IoMarkIrpPending(irp);
    }

    if (NT_SUCCESS(irp->IoStatus.Status) &&
        irp->IoStatus.Information == (ULONG_PTR)ctx->Len &&
        !RbIsDataPathFrozen() &&
        ext->Magic == RB_EXT_MAGIC &&
        ext->IsAttached &&
        ext->Stream == ctx->Stream &&
        !ext->Removed &&
        !rb_stream_view_mutating(ctx->Stream)) {
        PVOID tgt = RbMapIrpBuffer(irp);
        if (tgt) {
            PVOID tmp = ExAllocatePool2(POOL_FLAG_NON_PAGED, ctx->Len, RB_POOL_TAG);
            if (tmp) {
                RtlCopyMemory(tmp, tgt, ctx->Len);
                ctx->TmpBuf = tmp;
            }
        }
    }

    RbIoCompleteMark();
    RbNoteIoResult(ext, irp->IoStatus.Status);

    if (ctx->TmpBuf != NULL) {
        InterlockedIncrement(&g_Rb.FallbackInFlight);
        ExInitializeWorkItem(&ctx->WorkItem, RbReadFillWorker, ctx);
        ExQueueWorkItem(&ctx->WorkItem, DelayedWorkQueue);
    } else {
        InterlockedAdd(&g_Rb.ReadFillInFlightBytes, -(LONG)ctx->Len);
        RbDerefExt(ext);
        ExFreeToNPagedLookasideList(&g_Rb.ReadFillLa, ctx);
    }

    return STATUS_SUCCESS;
}

NTSTATUS RbReadSyncMissAndFill(PRB_DEV_EXT ext, PDEVICE_OBJECT dev, PIRP irp,
                               ULONG len, BOOLEAN admitted)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    PRB_READ_FILL_CTX ctx;
    NTSTATUS cst;

    if (!admitted ||
        len == 0 ||
        len > RB_READ_FILL_MAX_LEN ||
        RbIsDataPathFrozen() ||
        !ext->Stream ||
        rb_stream_view_mutating(ext->Stream)) {
        return RbDispatchPassthrough(ext, dev, irp);
    }

    if (InterlockedAdd(&g_Rb.ReadFillInFlightBytes, (LONG)len) > (LONG)RB_READ_FILL_POOL_CAP) {
        InterlockedAdd(&g_Rb.ReadFillInFlightBytes, -(LONG)len);
        RbNoteBypass(ext, RB_BYPASS_RESOURCE);
        return RbDispatchPassthrough(ext, dev, irp);
    }

    ctx = (PRB_READ_FILL_CTX)ExAllocateFromNPagedLookasideList(&g_Rb.ReadFillLa);
    if (!ctx) {
        InterlockedAdd(&g_Rb.ReadFillInFlightBytes, -(LONG)len);
        RbNoteBypass(ext, RB_BYPASS_RESOURCE);
        return RbDispatchPassthrough(ext, dev, irp);
    }

    ctx->Ext    = ext;
    ctx->Stream = ext->Stream;
    ctx->Gen    = rb_stream_view_gen(ext->Stream);
    ctx->Offset = sp->Parameters.Read.ByteOffset.QuadPart;
    ctx->Len    = len;
    ctx->TmpBuf = NULL;

    IoCopyCurrentIrpStackLocationToNext(irp);
    cst = IoSetCompletionRoutineEx(dev, irp, RbReadFillCompletion, ctx, TRUE, TRUE, TRUE);
    if (!NT_SUCCESS(cst)) {
        ExFreeToNPagedLookasideList(&g_Rb.ReadFillLa, ctx);
        InterlockedAdd(&g_Rb.ReadFillInFlightBytes, -(LONG)len);
        RbNoteBypass(ext, RB_BYPASS_RESOURCE);
        return RbDispatchPassthrough(ext, dev, irp);
    }

    return IoCallDriver(ext->LowerDevice, irp);
}

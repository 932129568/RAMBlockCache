/*
 * RAMBlockCache V12 FltMgr Minifilter — 数据路径（PreRead/PostRead/PreWrite/PreFlush）
 *
 * 关键契约：
 *   - FLTFL_CALLBACK_DATA_PAGING_IO 一律 FLT_PREOP_SUCCESS_NO_CALLBACK 透传；
 *   - FastIo 一律 FLT_PREOP_DISALLOW_FASTIO 转为 IRP 路径；
 *   - 读命中在 PreRead 就地完成（L1 自旋命中 或 PASSIVE 级 L2 命中）；
 *   - 读未命中在 PostRead 拷入非分页临时缓冲后由 FltQueueGenericWorkItem 异步回填（含 L2 晋升）；
 *   - Write-Back 对超出 KnownFileSize (VDL/EOF) 的扩展写透传交由 NTFS 安全推进 VDL；
 *   - 写回/直写通过 FltWriteFile 下发并同步丢弃 L2 旧条目，彻底免疫重入与陈旧读。
 */
#include "rb_flt_common.h"

static PVOID RbFltMapBuffer(PFLT_CALLBACK_DATA Data)
{
    PVOID buf = NULL;
    if (Data->Iopb->Parameters.Read.MdlAddress) {
        buf = MmGetSystemAddressForMdlSafe(Data->Iopb->Parameters.Read.MdlAddress,
                                           NormalPagePriority | MdlMappingNoExecute);
    } else {
        buf = Data->Iopb->Parameters.Read.ReadBuffer;
    }
    return buf;
}

static VOID NTAPI RbFltFillWorker(
    PFLT_GENERIC_WORKITEM WorkItem,
    PVOID FltObject,
    PVOID Context)
{
    PRB_FLT_READ_FILL_CTX fctx = (PRB_FLT_READ_FILL_CTX)Context;
    PRB_FLT_STREAM_CTX sctx = fctx->StreamCtx;
    UNREFERENCED_PARAMETER(FltObject);

    if (InterlockedCompareExchange(&g_RbFlt.Unloading, 0, 0) == 0 &&
        sctx &&
        InterlockedCompareExchange(&sctx->State, 0, 0) == RB_FLT_STREAM_ACTIVE_CACHED &&
        !sctx->PermanentBypass &&
        sctx->Stream &&
        !rb_stream_view_mutating(sctx->Stream)) {
        rb_read_commit_gen(sctx->Stream, (rb_u64)fctx->Offset,
                           fctx->TmpBuf, (size_t)fctx->Len, fctx->Gen);
        if (g_RbFlt.L2Enabled && fctx->Len == RB_FLT_L2_BLOCK_SIZE) {
            RbFltL2Promote(sctx->VolumeId, sctx->FileId,
                           (ULONG64)fctx->Offset, fctx->TmpBuf, fctx->Len);
        }
    }

    if (fctx->TmpBuf) {
        ExFreePoolWithTag(fctx->TmpBuf, RB_FLT_POOL_TAG);
        fctx->TmpBuf = NULL;
    }
    InterlockedAdd(&g_RbFlt.FillInFlightBytes, -(LONG)fctx->Len);
    if (sctx) {
        FltReleaseContext(sctx);
    }
    FltFreeGenericWorkItem(WorkItem);
    ExFreeToNPagedLookasideList(&g_RbFlt.FillCtxLa, fctx);
}

int RbFltWritebackCb(void *ctx, rb_u64 file_id, rb_u64 off, const void *data, size_t len)
{
    PRB_FLT_STREAM_CTX sctx = (PRB_FLT_STREAM_CTX)(ULONG_PTR)file_id;
    LARGE_INTEGER bo;
    ULONG written = 0;
    NTSTATUS st;
    UNREFERENCED_PARAMETER(ctx);

    if (!sctx || !sctx->Instance || !sctx->BackingFileObj || len > 0x80000000u) {
        return 1;
    }
    bo.QuadPart = (LONGLONG)off;
    st = FltWriteFile(sctx->Instance,
                      sctx->BackingFileObj,
                      &bo,
                      (ULONG)len,
                      (PVOID)data,
                      FLTFL_IO_OPERATION_NON_CACHED | FLTFL_IO_OPERATION_DO_NOT_UPDATE_BYTE_OFFSET,
                      &written,
                      NULL,
                      NULL);
    return (NT_SUCCESS(st) && written == (ULONG)len) ? 0 : 1;
}

int RbFltReadbackCb(void *ctx, rb_u64 file_id, rb_u64 off, void *buf, size_t len)
{
    PRB_FLT_STREAM_CTX sctx = (PRB_FLT_STREAM_CTX)(ULONG_PTR)file_id;
    LARGE_INTEGER bo;
    ULONG got = 0;
    NTSTATUS st;
    UNREFERENCED_PARAMETER(ctx);

    if (!sctx || !sctx->Instance || !sctx->BackingFileObj || len > 0x80000000u) {
        return 1;
    }
    bo.QuadPart = (LONGLONG)off;
    st = FltReadFile(sctx->Instance,
                     sctx->BackingFileObj,
                     &bo,
                     (ULONG)len,
                     buf,
                     FLTFL_IO_OPERATION_NON_CACHED | FLTFL_IO_OPERATION_DO_NOT_UPDATE_BYTE_OFFSET,
                     &got,
                     NULL,
                     NULL);
    return (NT_SUCCESS(st) && got == (ULONG)len) ? 0 : 1;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreRead(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    PRB_FLT_STREAM_CTX sctx = NULL;
    ULONG len;
    LONGLONG off;
    PVOID tgt;
    PRB_FLT_READ_FILL_CTX fctx;

    *CompletionContext = NULL;

    if (InterlockedCompareExchange(&g_RbFlt.Unloading, 0, 0) != 0 ||
        !g_RbFlt.ReadEnabledDefault) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    /* 硬边界：所有分页 I/O 绝不拦截，完全交还 Cc/Mm */
    if (FlagOn(Data->Iopb->IrpFlags, IRP_PAGING_IO | IRP_SYNCHRONOUS_PAGING_IO) ||
        FlagOn(Data->Flags, FLTFL_CALLBACK_DATA_PAGING_IO)) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    if (FLT_IS_FASTIO_OPERATION(Data)) {
        return FLT_PREOP_DISALLOW_FASTIO;
    }
    if (KeGetCurrentIrql() > APC_LEVEL) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    len = Data->Iopb->Parameters.Read.Length;
    off = Data->Iopb->Parameters.Read.ByteOffset.QuadPart;
    if (len == 0 || len > RB_FLT_FILL_MAX_LEN || off < 0) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    if (!NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                                        (PFLT_CONTEXT *)&sctx)) || !sctx) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    if (sctx->PermanentBypass ||
        InterlockedCompareExchange(&sctx->State, 0, 0) != RB_FLT_STREAM_ACTIVE_CACHED ||
        !sctx->Stream ||
        rb_stream_view_mutating(sctx->Stream)) {
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    tgt = RbFltMapBuffer(Data);
    if (tgt && rb_read_try_cache(sctx->Stream, (rb_u64)off, tgt, (size_t)len)) {
        Data->IoStatus.Status = STATUS_SUCCESS;
        Data->IoStatus.Information = len;
        FltReleaseContext(sctx);
        return FLT_PREOP_COMPLETE;
    }

    if (tgt && g_RbFlt.L2Enabled &&
        RbFltL2Lookup(sctx->VolumeId, sctx->FileId, (ULONG64)off, tgt, len)) {
        Data->IoStatus.Status = STATUS_SUCCESS;
        Data->IoStatus.Information = len;
        FltReleaseContext(sctx);
        return FLT_PREOP_COMPLETE;
    }

    if (InterlockedAdd(&g_RbFlt.FillInFlightBytes, (LONG)len) > (LONG)RB_FLT_FILL_POOL_CAP) {
        InterlockedAdd(&g_RbFlt.FillInFlightBytes, -(LONG)len);
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    fctx = (PRB_FLT_READ_FILL_CTX)ExAllocateFromNPagedLookasideList(&g_RbFlt.FillCtxLa);
    if (!fctx) {
        InterlockedAdd(&g_RbFlt.FillInFlightBytes, -(LONG)len);
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    fctx->WorkItem  = NULL;
    fctx->Instance  = FltObjects->Instance;
    fctx->StreamCtx = sctx;   /* 移交 sctx 引用给 PostRead */
    fctx->Gen       = rb_stream_view_gen(sctx->Stream);
    fctx->Offset    = off;
    fctx->Len       = len;
    fctx->TmpBuf    = NULL;

    *CompletionContext = fctx;
    return FLT_PREOP_SUCCESS_WITH_CALLBACK;
}

FLT_POSTOP_CALLBACK_STATUS FLTAPI RbFltPostRead(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects,
    PVOID CompletionContext, FLT_POST_OPERATION_FLAGS Flags)
{
    PRB_FLT_READ_FILL_CTX fctx = (PRB_FLT_READ_FILL_CTX)CompletionContext;
    PRB_FLT_STREAM_CTX sctx;
    UNREFERENCED_PARAMETER(FltObjects);

    if (!fctx) {
        return FLT_POSTOP_FINISHED_PROCESSING;
    }
    sctx = fctx->StreamCtx;

    if (!FlagOn(Flags, FLTFL_POST_OPERATION_DRAINING) &&
        InterlockedCompareExchange(&g_RbFlt.Unloading, 0, 0) == 0 &&
        NT_SUCCESS(Data->IoStatus.Status) &&
        Data->IoStatus.Information == (ULONG_PTR)fctx->Len &&
        sctx &&
        !sctx->PermanentBypass &&
        InterlockedCompareExchange(&sctx->State, 0, 0) == RB_FLT_STREAM_ACTIVE_CACHED &&
        sctx->Stream &&
        !rb_stream_view_mutating(sctx->Stream)) {
        PVOID tgt = RbFltMapBuffer(Data);
        if (tgt) {
            PVOID tmp = ExAllocatePool2(POOL_FLAG_NON_PAGED, fctx->Len, RB_FLT_POOL_TAG);
            if (tmp) {
                PFLT_GENERIC_WORKITEM wi = FltAllocateGenericWorkItem();
                if (wi) {
                    RtlCopyMemory(tmp, tgt, fctx->Len);
                    fctx->TmpBuf   = tmp;
                    fctx->WorkItem = wi;
                    if (NT_SUCCESS(FltQueueGenericWorkItem(wi, fctx->Instance,
                                                           RbFltFillWorker,
                                                           DelayedWorkQueue, fctx))) {
                        return FLT_POSTOP_FINISHED_PROCESSING;
                    }
                    FltFreeGenericWorkItem(wi);
                }
                ExFreePoolWithTag(tmp, RB_FLT_POOL_TAG);
            }
        }
    }

    InterlockedAdd(&g_RbFlt.FillInFlightBytes, -(LONG)fctx->Len);
    if (sctx) {
        FltReleaseContext(sctx);
    }
    ExFreeToNPagedLookasideList(&g_RbFlt.FillCtxLa, fctx);
    return FLT_POSTOP_FINISHED_PROCESSING;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreWrite(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    PRB_FLT_STREAM_CTX sctx = NULL;
    PRB_FLT_INSTANCE_CTX ictx = NULL;
    ULONG len;
    LONGLONG off;
    PVOID tgt;
    BOOLEAN extendingWrite;
    UNREFERENCED_PARAMETER(CompletionContext);

    if (InterlockedCompareExchange(&g_RbFlt.Unloading, 0, 0) != 0) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    if (FlagOn(Data->Iopb->IrpFlags, IRP_PAGING_IO | IRP_SYNCHRONOUS_PAGING_IO) ||
        FlagOn(Data->Flags, FLTFL_CALLBACK_DATA_PAGING_IO)) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    if (FLT_IS_FASTIO_OPERATION(Data)) {
        return FLT_PREOP_DISALLOW_FASTIO;
    }
    if (KeGetCurrentIrql() > APC_LEVEL) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    len = Data->Iopb->Parameters.Write.Length;
    off = Data->Iopb->Parameters.Write.ByteOffset.QuadPart;
    if (len == 0 || len > RB_FLT_FILL_MAX_LEN || off < 0) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    if (!NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                                        (PFLT_CONTEXT *)&sctx)) || !sctx) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    if (!NT_SUCCESS(FltGetInstanceContext(FltObjects->Instance, (PFLT_CONTEXT *)&ictx)) || !ictx) {
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    if (sctx->PermanentBypass ||
        InterlockedCompareExchange(&sctx->State, 0, 0) != RB_FLT_STREAM_ACTIVE_CACHED ||
        !sctx->Stream ||
        rb_stream_view_mutating(sctx->Stream) ||
        !ictx->WriteEnabled) {
        FltReleaseContext(ictx);
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    /* 写入即丢弃该文件在 L2 的旧条目，防止回退读到写前陈旧数据 */
    if (g_RbFlt.L2Enabled && KeGetCurrentIrql() == PASSIVE_LEVEL) {
        RbFltL2DropFile(sctx->VolumeId, sctx->FileId);
    }

    /* VDL/EOF 保护：若写超出 KnownFileSize，必须透传交由 NTFS 推进 EOF/VDL */
    extendingWrite = (off + (LONGLONG)len > sctx->KnownFileSize);
    if (extendingWrite) {
        InterlockedIncrement64(&g_RbFlt.VdlPassthroughs);
        if (KeGetCurrentIrql() == PASSIVE_LEVEL) {
            if (rb_stream_has_dirty_range(sctx->Stream, (rb_u64)off, (size_t)len)) {
                rb_stream_flush(sctx->Stream, 1);
            }
            rb_stream_invalidate(sctx->Stream, (rb_u64)off, (rb_u64)len);
            sctx->KnownFileSize = off + (LONGLONG)len;
        }
        FltReleaseContext(ictx);
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    tgt = RbFltMapBuffer(Data);
    if (ictx->WriteBack && tgt && KeGetCurrentIrql() == PASSIVE_LEVEL) {
        rb_write_pre pre;
        rb_direct_range direct[32];
        ULONG dcnt = 0;
        NTSTATUS ws;
        RtlZeroMemory(&pre, sizeof(pre));
        ws = rb_write_ex(sctx->Stream, (rb_u64)off, tgt, (size_t)len,
                         direct, &dcnt, 32, &pre);
        if (NT_SUCCESS(ws) && dcnt == 0) {
            Data->IoStatus.Status = STATUS_SUCCESS;
            Data->IoStatus.Information = len;
            FltReleaseContext(ictx);
            FltReleaseContext(sctx);
            return FLT_PREOP_COMPLETE;
        }
    }

    /* 直写或未能全吸收：先刷脏并失效区间，确保磁盘与缓存零撕裂 */
    if (KeGetCurrentIrql() == PASSIVE_LEVEL) {
        if (rb_stream_has_dirty_range(sctx->Stream, (rb_u64)off, (size_t)len)) {
            rb_stream_flush(sctx->Stream, 1);
        }
        rb_stream_invalidate(sctx->Stream, (rb_u64)off, (rb_u64)len);
    }

    FltReleaseContext(ictx);
    FltReleaseContext(sctx);
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreFlush(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    PRB_FLT_STREAM_CTX sctx = NULL;
    UNREFERENCED_PARAMETER(CompletionContext);

    if (KeGetCurrentIrql() > PASSIVE_LEVEL) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    if (NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                                       (PFLT_CONTEXT *)&sctx)) && sctx) {
        if (sctx->Stream && rb_stream_has_dirty_range(sctx->Stream, 0, (size_t)-1)) {
            rb_stream_flush(sctx->Stream, 1);
            if (rb_stream_has_dirty_range(sctx->Stream, 0, (size_t)-1)) {
                /* I48 fail-closed：刷脏未收敛绝不静默下发误导上层 */
                FltReleaseContext(sctx);
                Data->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
                Data->IoStatus.Information = 0;
                return FLT_PREOP_COMPLETE;
            }
        }
        FltReleaseContext(sctx);
    }
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

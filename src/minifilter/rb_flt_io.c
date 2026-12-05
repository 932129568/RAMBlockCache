/*
 * RAMBlockCache V12.2 FltMgr Minifilter — 极致数据路径（64KB FastIo 零 IRP + 64B per-CPU + 低内存避让）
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
        InterlockedCompareExchange(&g_RbFlt.LowMemActive, 0, 0) == 0 &&
        sctx &&
        InterlockedCompareExchange(&sctx->State, 0, 0) == RB_FLT_STREAM_ACTIVE_CACHED &&
        !sctx->PermanentBypass &&
        sctx->Stream &&
        !rb_stream_view_mutating(sctx->Stream)) {
        rb_read_commit_gen(sctx->Stream, (rb_u64)fctx->Offset,
                           fctx->TmpBuf, (size_t)fctx->Len, fctx->Gen);
        if (g_RbFlt.L2Enabled && fctx->Len >= RB_FLT_L2_BLOCK_SIZE) {
            ULONG off2;
            for (off2 = 0; off2 + RB_FLT_L2_BLOCK_SIZE <= fctx->Len; off2 += RB_FLT_L2_BLOCK_SIZE) {
                RbFltL2Promote(sctx->VolumeId, sctx->FileId,
                               (ULONG64)fctx->Offset + off2,
                               (const UCHAR *)fctx->TmpBuf + off2, RB_FLT_L2_BLOCK_SIZE);
            }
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
    /* [FIX 2026-12-06 338-compile] FLTFL_CALLBACK_DATA_PAGING_IO 不存在
     * （fltKernel.h 只定义 IRP_OPERATION/FAST_IO_OPERATION/FS_FILTER_OPERATION/
     * SYSTEM_BUFFER/GENERATED_IO）。分页 IO 判定由 IrpFlags 完成即可。 */
    if (FlagOn(Data->Iopb->IrpFlags, IRP_PAGING_IO | IRP_SYNCHRONOUS_PAGING_IO)) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    if (KeGetCurrentIrql() > APC_LEVEL) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    len = Data->Iopb->Parameters.Read.Length;
    off = Data->Iopb->Parameters.Read.ByteOffset.QuadPart;
    if (len == 0 || len > RB_FLT_FILL_MAX_LEN || off < 0) {
        return FLT_IS_FASTIO_OPERATION(Data) ? FLT_PREOP_DISALLOW_FASTIO : FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    if (!NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                                        (PFLT_CONTEXT *)&sctx)) || !sctx) {
        return FLT_IS_FASTIO_OPERATION(Data) ? FLT_PREOP_DISALLOW_FASTIO : FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    if (sctx->PermanentBypass ||
        InterlockedCompareExchange(&sctx->State, 0, 0) != RB_FLT_STREAM_ACTIVE_CACHED ||
        !sctx->Stream ||
        rb_stream_view_mutating(sctx->Stream)) {
        FltReleaseContext(sctx);
        return FLT_IS_FASTIO_OPERATION(Data) ? FLT_PREOP_DISALLOW_FASTIO : FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    /* [V12.2 OPT] FastIo <= 64KB 零 IRP 极速命中：从 64KB Lookaside 池暂存并 __try 写回 */
    if (FLT_IS_FASTIO_OPERATION(Data)) {
        if (len <= RB_FLT_FASTIO_MAX_LEN &&
            KeGetCurrentIrql() == PASSIVE_LEVEL &&
            Data->Iopb->Parameters.Read.ReadBuffer != NULL) {
            PVOID stage = ExAllocateFromNPagedLookasideList(&g_RbFlt.FastIoBufLa);
            if (stage) {
                if (rb_read_try_cache(sctx->Stream, (rb_u64)off, stage, (size_t)len)) {
                    BOOLEAN copied = FALSE;
                    __try {
                        if (Data->RequestorMode != KernelMode) {
                            ProbeForWrite(Data->Iopb->Parameters.Read.ReadBuffer, len, 1);
                        }
                        RtlCopyMemory(Data->Iopb->Parameters.Read.ReadBuffer, stage, len);
                        copied = TRUE;
                    } __except (EXCEPTION_EXECUTE_HANDLER) {
                        copied = FALSE;
                    }
                    if (copied) {
                        ExFreeToNPagedLookasideList(&g_RbFlt.FastIoBufLa, stage);
                        g_RbFlt.CpuSlots[RbFltCpuIdx()].FastIoHits++;
                        Data->IoStatus.Status = STATUS_SUCCESS;
                        Data->IoStatus.Information = len;
                        RbFltMaybePrefetch(sctx, off, len);
                        FltReleaseContext(sctx);
                        return FLT_PREOP_COMPLETE;
                    }
                }
                ExFreeToNPagedLookasideList(&g_RbFlt.FastIoBufLa, stage);
            }
        }
        FltReleaseContext(sctx);
        return FLT_PREOP_DISALLOW_FASTIO;
    }

    tgt = RbFltMapBuffer(Data);
    if (tgt && rb_read_try_cache(sctx->Stream, (rb_u64)off, tgt, (size_t)len)) {
        Data->IoStatus.Status = STATUS_SUCCESS;
        Data->IoStatus.Information = len;
        RbFltMaybePrefetch(sctx, off, len);
        FltReleaseContext(sctx);
        return FLT_PREOP_COMPLETE;
    }

    if (tgt && g_RbFlt.L2Enabled &&
        RbFltL2Lookup(sctx->VolumeId, sctx->FileId, (ULONG64)off, tgt, len)) {
        Data->IoStatus.Status = STATUS_SUCCESS;
        Data->IoStatus.Information = len;
        RbFltMaybePrefetch(sctx, off, len);
        FltReleaseContext(sctx);
        return FLT_PREOP_COMPLETE;
    }

    RbFltMaybePrefetch(sctx, off, len);

    if (InterlockedCompareExchange(&g_RbFlt.LowMemActive, 0, 0) != 0) {
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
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
    fctx->StreamCtx = sctx;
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
        InterlockedCompareExchange(&g_RbFlt.LowMemActive, 0, 0) == 0 &&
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
    /* [FIX 2026-12-06 338-compile] FLTFL_CALLBACK_DATA_PAGING_IO 不存在
     * （fltKernel.h 只定义 IRP_OPERATION/FAST_IO_OPERATION/FS_FILTER_OPERATION/
     * SYSTEM_BUFFER/GENERATED_IO）。分页 IO 判定由 IrpFlags 完成即可。 */
    if (FlagOn(Data->Iopb->IrpFlags, IRP_PAGING_IO | IRP_SYNCHRONOUS_PAGING_IO)) {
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

    if (g_RbFlt.L2Enabled && KeGetCurrentIrql() == PASSIVE_LEVEL) {
        RbFltL2DropFile(sctx->VolumeId, sctx->FileId);
    }

    extendingWrite = (off + (LONGLONG)len > sctx->KnownFileSize);
    if (extendingWrite) {
        InterlockedIncrement64(&g_RbFlt.VdlPassthroughs);
        if (KeGetCurrentIrql() == PASSIVE_LEVEL) {
            if (rb_stream_has_dirty_range(sctx->Stream, (rb_u64)off, (size_t)len)) {
                rb_stream_flush(sctx->Stream, 1);
            }
            /* [FIX 2026-12-06 338-compile] rb_stream_invalidate 不存在，
             * cache.h:237 的真实名字是 rb_stream_invalidate_range。 */
            rb_stream_invalidate_range(sctx->Stream, (rb_u64)off, (rb_u64)len);
            sctx->KnownFileSize = off + (LONGLONG)len;
        }
        FltReleaseContext(ictx);
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    tgt = RbFltMapBuffer(Data);
    if (ictx->WriteBack && tgt && KeGetCurrentIrql() == PASSIVE_LEVEL &&
        InterlockedCompareExchange(&g_RbFlt.LowMemActive, 0, 0) == 0) {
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

    if (KeGetCurrentIrql() == PASSIVE_LEVEL) {
        if (rb_stream_has_dirty_range(sctx->Stream, (rb_u64)off, (size_t)len)) {
            rb_stream_flush(sctx->Stream, 1);
        }
        /* [FIX 2026-12-06 338-compile] 同上：真实名字是 rb_stream_invalidate_range。 */
        rb_stream_invalidate_range(sctx->Stream, (rb_u64)off, (rb_u64)len);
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

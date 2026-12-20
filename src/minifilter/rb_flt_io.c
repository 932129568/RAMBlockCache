/*
 * RAMBlockCache V12 FltMgr Minifilter read cache and write-through path.
 */
#include "rb_flt_common.h"
#include "../core/read_plan.h"
#ifdef RB_V13_LAB
#include "rb_read_delivery.h"
#endif

static BOOLEAN RbFltStreamActive(PRB_FLT_STREAM_CTX sctx)
{
    /* These gates are sampled repeatedly on the read path. Writers publish
       changes atomically; readers only need acquire loads of the shared flags. */
    return ReadAcquire(&g_RbFlt.Unloading) == 0 &&
           ReadAcquire(&g_RbFlt.LowMemActive) == 0 &&
           g_RbFlt.ReadEnabledDefault &&
           ReadAcquire(&sctx->State) == RB_FLT_STREAM_ACTIVE_CACHED;
}

static BOOLEAN RbFltReadEligible(PRB_FLT_STREAM_CTX sctx, PFILE_OBJECT fileObject)
{
#ifdef RB_V13_LAB
    return RbFltStreamActive(sctx) && sctx->BackingFileObj == fileObject &&
           !FlagOn(fileObject->Flags, FO_CLEANUP_COMPLETE) &&
           RbFltVerifyOwnerSections(sctx, fileObject);
#else
    PSECTION_OBJECT_POINTERS sections = fileObject->SectionObjectPointer;
    return RbFltStreamActive(sctx) && sctx->BackingFileObj == fileObject &&
           !FlagOn(fileObject->Flags, FO_CLEANUP_COMPLETE) &&
           sections && !sections->DataSectionObject && !sections->ImageSectionObject;
#endif
}

#ifndef RB_V13_LAB
static PVOID RbFltMapReadBuffer(PFLT_CALLBACK_DATA Data, ULONG Length)
{
    PMDL mdl = Data->Iopb->Parameters.Read.MdlAddress;
    if (!mdl || MmGetMdlByteCount(mdl) < Length) {
        return NULL;
    }
    return MmGetSystemAddressForMdlSafe(mdl, NormalPagePriority | MdlMappingNoExecute);
}
#endif

static VOID RbFltReleaseFill(PRB_FLT_READ_FILL_CTX fill)
{
#ifdef RB_V13_LAB
    /* Covers failures before the swap and draining callbacks. A queued
       worker receives an empty target, never a live user mapping. */
    RbReleaseReadTarget(&fill->Target, &g_RbFlt.OwnedPins);
#endif
    ExFreeToNPagedLookasideList(fill->StageList, fill->TmpBuf);
    InterlockedAdd(&g_RbFlt.FillInFlightBytes, -(LONG)RB_FLT_FASTIO_MAX_LEN);
    FltReleaseContext(fill->StreamCtx);
    ExFreeToNPagedLookasideList(&g_RbFlt.FillCtxLa, fill);
}

static VOID NTAPI RbFltFillWorker(
    PFLT_GENERIC_WORKITEM WorkItem,
    PVOID FltObject,
    PVOID Context)
{
    PRB_FLT_READ_FILL_CTX fill = (PRB_FLT_READ_FILL_CTX)Context;
    PRB_FLT_STREAM_CTX sctx = fill->StreamCtx;
    UNREFERENCED_PARAMETER(FltObject);

    if (RbFltStreamActive(sctx)) {
        PUCHAR input = (PUCHAR)fill->TmpBuf;
#ifdef RB_V13_LAB
        input += fill->FillPrefix;
#endif
        rb_read_commit_gen(sctx->Stream, (rb_u64)fill->FillOffset,
                           input, (size_t)fill->FillLength, fill->Gen);
    }

    RbFltReleaseFill(fill);
    FltFreeGenericWorkItem(WorkItem);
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
    PRB_FLT_READ_FILL_CTX fill;
    RB_FLT_CPU_SLOT *stats;
    size_t fillPrefix;
    size_t fillLength;
    PFILE_OBJECT fileObject = FltObjects->FileObject;
    ULONG len;
    LONGLONG off;
    PVOID originalBuffer;
#ifdef RB_V13_LAB
    RB_READ_TARGET target;
#endif
    PVOID buffer;
    PVOID stage;
    PNPAGED_LOOKASIDE_LIST stageList;
    RB_FLT_STAGE_CLASS stageClass;
    PMDL mdl;

    *CompletionContext = NULL;
#ifdef RB_V13_LAB
    /* Normal direct I/O only. MDL completion, system buffers and chained
       layouts have their own ownership and completion contracts. */
    if (Data->Iopb->MinorFunction != 0 || FLT_IS_SYSTEM_BUFFER(Data)) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
#endif
    if (FlagOn(Data->Iopb->IrpFlags, IRP_PAGING_IO | IRP_SYNCHRONOUS_PAGING_IO)) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    /* [FIX 2026-12-11] Keep buffered reads and file-pointer updates in Windows. */
    if (!FLT_IS_IRP_OPERATION(Data) || Data->RequestorMode != UserMode ||
        !FlagOn(Data->Iopb->IrpFlags, IRP_NOCACHE) ||
        KeGetCurrentIrql() > APC_LEVEL || !g_RbFlt.ReadEnabledDefault ||
        !fileObject || !FlagOn(fileObject->Flags, FO_NO_INTERMEDIATE_BUFFERING) ||
        FlagOn(fileObject->Flags, FO_SYNCHRONOUS_IO | FO_CLEANUP_COMPLETE)) {
        RbFltCountAdmission(RbFltDiagReadFlags);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    len = Data->Iopb->Parameters.Read.Length;
    off = Data->Iopb->Parameters.Read.ByteOffset.QuadPart;
    if (len == 0 || len > RB_FLT_FASTIO_MAX_LEN || off < 0 ||
        off > MAXLONGLONG - (LONGLONG)len) {
        RbFltCountAdmission(RbFltDiagReadRange);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    if (!NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, fileObject,
                                       (PFLT_CONTEXT *)&sctx))) {
        RbFltCountAdmission(RbFltDiagReadContext);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    if (!RbFltReadEligible(sctx, fileObject) ||
        (ULONG64)off % sctx->SectorSize != 0 || len % sctx->SectorSize != 0 ||
        off + len > sctx->KnownFileSize) {
        RbFltCountAdmission(RbFltDiagReadStream);
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    mdl = Data->Iopb->Parameters.Read.MdlAddress;
    originalBuffer = mdl ? MmGetMdlVirtualAddress(mdl) : Data->Iopb->Parameters.Read.ReadBuffer;
#ifdef RB_V13_LAB
    if (((ULONG_PTR)originalBuffer & sctx->AlignmentMask) != 0 ||
        !RbAcquireReadTarget(&target, mdl, originalBuffer, len,
            FltGetRequestorProcess(Data) == PsGetCurrentProcess(), &g_RbFlt.OwnedPins)) {
        RbFltCountAdmission(RbFltDiagReadBuffer);
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    buffer = target.Mapping;
#else
    if (!originalBuffer || ((ULONG_PTR)originalBuffer & sctx->AlignmentMask) != 0 ||
        (!mdl && !NT_SUCCESS(FltLockUserBuffer(Data)))) {
        RbFltCountAdmission(RbFltDiagReadBuffer);
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    buffer = RbFltMapReadBuffer(Data, len);
    if (!buffer) {
        RbFltCountAdmission(RbFltDiagReadBuffer);
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

#endif
    stats = &g_RbFlt.CpuSlots[RbFltCpuIdx()];
    InterlockedIncrement64(&stats->ReadRequests);
    if (InterlockedAdd(&g_RbFlt.FillInFlightBytes, (LONG)RB_FLT_FASTIO_MAX_LEN) >
            (LONG)RB_FLT_FILL_POOL_CAP) {
#ifdef RB_V13_LAB
        RbReleaseReadTarget(&target, &g_RbFlt.OwnedPins);
#endif
        InterlockedAdd(&g_RbFlt.FillInFlightBytes, -(LONG)RB_FLT_FASTIO_MAX_LEN);
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    if (len <= RB_FLT_STAGE_SMALL) {
        stageClass = RbFltStageSmall;
    } else if (len <= RB_FLT_STAGE_MEDIUM) {
        stageClass = RbFltStageMedium;
    } else {
        stageClass = RbFltStageLarge;
    }
    stageList = &g_RbFlt.ReadStageLa[stageClass];
    stage = ExAllocateFromNPagedLookasideList(stageList);
    /* Baseline has no maintenance thread. Age only on eligible reads, in ms. */
    rb_engine_observe_time(g_RbFlt.Engine, KeQueryInterruptTime() / 10000ULL);
    if (stage && RbFltReadEligible(sctx, fileObject) &&
        rb_read_try_cache(sctx->Stream, (rb_u64)off, stage, (size_t)len) &&
        RbFltReadEligible(sctx, fileObject)) {
        RtlCopyMemory(buffer, stage, len);
#ifdef RB_V13_LAB
        RbReleaseReadTarget(&target, &g_RbFlt.OwnedPins);
#endif
        ExFreeToNPagedLookasideList(stageList, stage);
        InterlockedAdd(&g_RbFlt.FillInFlightBytes, -(LONG)RB_FLT_FASTIO_MAX_LEN);
        FltReleaseContext(sctx);
        InterlockedIncrement64(&stats->L1Hits);
        InterlockedAdd64(&stats->L1HitBytes, (LONG64)len);
        Data->IoStatus.Status = STATUS_SUCCESS;
        Data->IoStatus.Information = len;
        return FLT_PREOP_COMPLETE;
    }

    /* Even a partial-block request can hit, but the fill worker only commits
     * fully covered blocks. Leave a miss with no whole block to the filesystem. */
    fill = NULL;
    if (stage && RbFltReadEligible(sctx, fileObject)) {
        fillLength = rb_read_full_blocks((rb_u64)off, len,
                                        rb_engine_block_size(g_RbFlt.Engine), &fillPrefix);
        if (fillLength != 0) {
            fill = ExAllocateFromNPagedLookasideList(&g_RbFlt.FillCtxLa);
        } else {
            RbFltCountAdmission(RbFltDiagReadNoFullBlock);
        }
    }
    if (!fill) {
#ifdef RB_V13_LAB
        RbReleaseReadTarget(&target, &g_RbFlt.OwnedPins);
#endif
        if (stage) {
            ExFreeToNPagedLookasideList(stageList, stage);
        }
        InterlockedAdd(&g_RbFlt.FillInFlightBytes, -(LONG)RB_FLT_FASTIO_MAX_LEN);
        FltReleaseContext(sctx);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    fill->StreamCtx = sctx;
    fill->Gen       = rb_stream_view_gen(sctx->Stream);
    fill->FillOffset = off + (LONGLONG)fillPrefix;
    fill->ReadLength = len;
    fill->FillPrefix = (ULONG)fillPrefix;
    fill->FillLength = (ULONG)fillLength;
    fill->TmpBuf    = stage;
    fill->StageList = stageList;
#ifdef RB_V13_LAB
    fill->Target = target;
    /* The original MDL locks pages, not their contents. Read misses into
       private storage so caller writes can never become cache fills. The
       length is already a sector multiple. Discard partial hit scratch. */
    if (((ULONG_PTR)stage & sctx->AlignmentMask) != 0 ||
        !RbFltReadEligible(sctx, fileObject)) {
        RbFltReleaseFill(fill);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    mdl = IoAllocateMdl(stage, len, FALSE, FALSE, NULL);
    if (!mdl) {
        RbFltReleaseFill(fill);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    RtlZeroMemory(stage, len);
    MmBuildMdlForNonPagedPool(mdl);
    /* FltMgr owns the MDL after insertion. We own the stage until delivery
       and (if queued) the final commit have both completed. */
    Data->Iopb->Parameters.Read.ReadBuffer = stage;
    Data->Iopb->Parameters.Read.MdlAddress = mdl;
    FltSetCallbackDataDirty(Data);
#endif
    *CompletionContext = fill;
    return FLT_PREOP_SUCCESS_WITH_CALLBACK;
}

FLT_POSTOP_CALLBACK_STATUS FLTAPI RbFltPostRead(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects,
    PVOID CompletionContext, FLT_POST_OPERATION_FLAGS Flags)
{
    PRB_FLT_READ_FILL_CTX fill = (PRB_FLT_READ_FILL_CTX)CompletionContext;

#ifdef RB_V13_LAB
    if (fill && !FlagOn(Flags, FLTFL_POST_OPERATION_DRAINING)) {
        /* Completion must deliver actual bytes even after cache revocation,
           low-memory transitions or worker allocation failure. */
        RB_DELIVERY_RESULT result = RbDeliverPrivateRead(
            fill->Target.Mapping, fill->TmpBuf, fill->ReadLength, Data->IoStatus.Information,
            NT_SUCCESS(Data->IoStatus.Status) && Data->IoStatus.Status != STATUS_REPARSE,
            Data->IoStatus.Status == STATUS_BUFFER_OVERFLOW);
        RbReleaseReadTarget(&fill->Target, &g_RbFlt.OwnedPins);
        if (result == RbDeliveryInvalid) {
            Data->IoStatus.Status = STATUS_DATA_ERROR;
            Data->IoStatus.Information = 0;
        } else if (result == RbDeliveryCanFill && RbFltStreamActive(fill->StreamCtx)) {
            PFLT_GENERIC_WORKITEM workItem = FltAllocateGenericWorkItem();
            if (workItem) {
                if (NT_SUCCESS(FltQueueGenericWorkItem(workItem, FltObjects->Instance,
                                                       RbFltFillWorker,
                                                       DelayedWorkQueue, fill))) {
                    return FLT_POSTOP_FINISHED_PROCESSING;
                }
                FltFreeGenericWorkItem(workItem);
            }
        }
    }
#else
    if (fill && !FlagOn(Flags, FLTFL_POST_OPERATION_DRAINING) &&
        NT_SUCCESS(Data->IoStatus.Status) &&
        Data->IoStatus.Information == (ULONG_PTR)fill->ReadLength &&
        RbFltStreamActive(fill->StreamCtx)) {
        PVOID buffer = RbFltMapReadBuffer(Data, fill->ReadLength);
        if (buffer) {
            PFLT_GENERIC_WORKITEM workItem = FltAllocateGenericWorkItem();
            if (workItem) {
                RtlCopyMemory(fill->TmpBuf, (PUCHAR)buffer + fill->FillPrefix, fill->FillLength);
                if (NT_SUCCESS(FltQueueGenericWorkItem(workItem, FltObjects->Instance,
                                                       RbFltFillWorker,
                                                       DelayedWorkQueue, fill))) {
                    return FLT_POSTOP_FINISHED_PROCESSING;
                }
                FltFreeGenericWorkItem(workItem);
            }
        }
    }

#endif
    if (fill) {
        RbFltReleaseFill(fill);
    }
    return FLT_POSTOP_FINISHED_PROCESSING;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreWrite(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    UNREFERENCED_PARAMETER(CompletionContext);

    if (FlagOn(Data->Iopb->IrpFlags, IRP_PAGING_IO)) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    /* [FIX 2026-12-11] Revoke before forwarding any write, including appends,
     * large writes, Fast I/O, and writes that are later cancelled or fail. */
    RbFltRevokeStreamCache(FltObjects, RB_FLT_STREAM_BYPASS_CONCURRENT);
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

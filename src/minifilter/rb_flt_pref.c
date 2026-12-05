/*
 * RAMBlockCache V12.2 FltMgr Minifilter — 自适应阶梯异步顺序预读引擎
 *
 * 按连续命中深度（SeqStreak）动态爬坡预读窗口：
 *   SeqStreak 2..3  -> 256 KB
 *   SeqStreak 4..7  -> 512 KB
 *   SeqStreak >= 8  -> 1024 KB (1 MB)
 * 低内存压力期间（g_RbFlt.LowMemActive != 0）自动暂停预读。
 */
#include "rb_flt_common.h"

typedef struct _RB_FLT_PREF_JOB {
    PFLT_GENERIC_WORKITEM WorkItem;
    PRB_FLT_STREAM_CTX    StreamCtx;
    rb_u64                Gen;
    LONGLONG              Offset;
    ULONG                 Len;
} RB_FLT_PREF_JOB, *PRB_FLT_PREF_JOB;

static VOID NTAPI RbFltPrefetchWorker(
    PFLT_GENERIC_WORKITEM WorkItem,
    PVOID FltObject,
    PVOID Context)
{
    PRB_FLT_PREF_JOB job = (PRB_FLT_PREF_JOB)Context;
    PRB_FLT_STREAM_CTX sctx = job->StreamCtx;
    PVOID buf = NULL;
    LARGE_INTEGER bo;
    ULONG got = 0;
    NTSTATUS st;
    UNREFERENCED_PARAMETER(FltObject);

    if (InterlockedCompareExchange(&g_RbFlt.Unloading, 0, 0) == 0 &&
        InterlockedCompareExchange(&g_RbFlt.LowMemActive, 0, 0) == 0 &&
        sctx &&
        !sctx->PermanentBypass &&
        InterlockedCompareExchange(&sctx->State, 0, 0) == RB_FLT_STREAM_ACTIVE_CACHED &&
        sctx->Stream &&
        sctx->Instance &&
        sctx->BackingFileObj &&
        !rb_stream_view_mutating(sctx->Stream)) {
        buf = ExAllocatePool2(POOL_FLAG_NON_PAGED, job->Len, RB_FLT_POOL_TAG);
        if (buf) {
            bo.QuadPart = job->Offset;
            st = FltReadFile(sctx->Instance,
                             sctx->BackingFileObj,
                             &bo,
                             job->Len,
                             buf,
                             FLTFL_IO_OPERATION_NON_CACHED | FLTFL_IO_OPERATION_DO_NOT_UPDATE_BYTE_OFFSET,
                             &got,
                             NULL,
                             NULL);
            if (NT_SUCCESS(st) && got > 0 &&
                !sctx->PermanentBypass &&
                InterlockedCompareExchange(&sctx->State, 0, 0) == RB_FLT_STREAM_ACTIVE_CACHED &&
                !rb_stream_view_mutating(sctx->Stream)) {
                rb_read_commit_gen(sctx->Stream, (rb_u64)job->Offset,
                                   buf, (size_t)got, job->Gen);
                if (g_RbFlt.L2Enabled && got >= RB_FLT_L2_BLOCK_SIZE) {
                    ULONG off2 = 0;
                    for (off2 = 0; off2 + RB_FLT_L2_BLOCK_SIZE <= got; off2 += RB_FLT_L2_BLOCK_SIZE) {
                        RbFltL2Promote(sctx->VolumeId, sctx->FileId,
                                       (ULONG64)job->Offset + off2,
                                       (const UCHAR *)buf + off2, RB_FLT_L2_BLOCK_SIZE);
                    }
                }
            }
            ExFreePoolWithTag(buf, RB_FLT_POOL_TAG);
        }
    }

    if (sctx) {
        InterlockedExchange(&sctx->PrefetchInFlight, 0);
        FltReleaseContext(sctx);
    }
    FltFreeGenericWorkItem(WorkItem);
    ExFreePoolWithTag(job, RB_FLT_POOL_TAG);
}

VOID RbFltMaybePrefetch(PRB_FLT_STREAM_CTX sctx, LONGLONG off, ULONG len)
{
    LONGLONG nextOff;
    ULONG prefLen;
    LONG streak;
    PRB_FLT_PREF_JOB job;
    PFLT_GENERIC_WORKITEM wi;

    if (!g_RbFlt.PrefetchEnabled || !sctx || !sctx->Stream ||
        sctx->PermanentBypass ||
        InterlockedCompareExchange(&g_RbFlt.LowMemActive, 0, 0) != 0 ||
        InterlockedCompareExchange(&g_RbFlt.Unloading, 0, 0) != 0) {
        return;
    }

    if (off == sctx->LastReadEnd) {
        streak = InterlockedIncrement(&sctx->SeqStreak);
    } else {
        streak = InterlockedExchange(&sctx->SeqStreak, 1);
        streak = 1;
    }
    sctx->LastReadEnd = off + (LONGLONG)len;

    if (streak < 2) {
        return;
    }

    if (streak >= 8) {
        prefLen = RB_FLT_PREF_MAX;
    } else if (streak >= 4) {
        prefLen = RB_FLT_PREF_MID;
    } else {
        prefLen = RB_FLT_PREF_MIN;
    }

    nextOff = off + (LONGLONG)len;
    if (sctx->KnownFileSize <= nextOff) {
        return;
    }
    if (nextOff + (LONGLONG)prefLen > sctx->KnownFileSize) {
        prefLen = (ULONG)(sctx->KnownFileSize - nextOff);
    }
    if (prefLen == 0) {
        return;
    }

    if (InterlockedCompareExchange(&sctx->PrefetchInFlight, 1, 0) != 0) {
        return;
    }

    job = (PRB_FLT_PREF_JOB)ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(*job), RB_FLT_POOL_TAG);
    if (!job) {
        InterlockedExchange(&sctx->PrefetchInFlight, 0);
        return;
    }
    wi = FltAllocateGenericWorkItem();
    if (!wi) {
        ExFreePoolWithTag(job, RB_FLT_POOL_TAG);
        InterlockedExchange(&sctx->PrefetchInFlight, 0);
        return;
    }

    FltReferenceContext(sctx);
    job->WorkItem  = wi;
    job->StreamCtx = sctx;
    job->Gen       = rb_stream_view_gen(sctx->Stream);
    job->Offset    = nextOff;
    job->Len       = prefLen;

    if (!NT_SUCCESS(FltQueueGenericWorkItem(wi, sctx->Instance,
                                            RbFltPrefetchWorker,
                                            DelayedWorkQueue, job))) {
        FltReleaseContext(sctx);
        FltFreeGenericWorkItem(wi);
        ExFreePoolWithTag(job, RB_FLT_POOL_TAG);
        InterlockedExchange(&sctx->PrefetchInFlight, 0);
        return;
    }

    g_RbFlt.CpuSlots[RbFltCpuIdx()].PrefetchIssued++;
}

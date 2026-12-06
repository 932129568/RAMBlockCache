/*
 * RAMBlockCache V12.2 FltMgr Minifilter — 驱动入口、低内存自动收缩、后台刷脏与端口接线
 */
#include "rb_flt_common.h"

RB_FLT_GLOB g_RbFlt = { 0 };

static VOID RbFltOpenLowMemEvent(VOID)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES oa;
    HANDLE h = NULL;
    PKEVENT ev = NULL;

    RtlInitUnicodeString(&name, L"\\KernelObjects\\LowMemoryCondition");
    InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenEvent(&h, EVENT_QUERY_STATE | SYNCHRONIZE, &oa))) {
        if (NT_SUCCESS(ObReferenceObjectByHandle(h, EVENT_QUERY_STATE | SYNCHRONIZE,
                                                 *ExEventObjectType, KernelMode,
                                                 (PVOID *)&ev, NULL))) {
            g_RbFlt.LowMemHandle = h;
            g_RbFlt.LowMemEvent  = ev;
            return;
        }
        ZwClose(h);
    }
}

static VOID RbFltCloseLowMemEvent(VOID)
{
    if (g_RbFlt.LowMemEvent) {
        ObDereferenceObject(g_RbFlt.LowMemEvent);
        g_RbFlt.LowMemEvent = NULL;
    }
    if (g_RbFlt.LowMemHandle) {
        ZwClose(g_RbFlt.LowMemHandle);
        g_RbFlt.LowMemHandle = NULL;
    }
}

static VOID NTAPI RbFltFlushThreadProc(PVOID StartContext)
{
    PVOID waits[3];
    ULONG nWaits = 2;
    LARGE_INTEGER to;
    UNREFERENCED_PARAMETER(StartContext);

    waits[0] = &g_RbFlt.FlushStop;
    waits[1] = &g_RbFlt.FlushWake;
    if (g_RbFlt.LowMemEvent) {
        waits[2] = g_RbFlt.LowMemEvent;
        nWaits = 3;
    }

    for (;;) {
        ULONG ms = g_RbFlt.FlushIntervalMs;
        NTSTATUS wt;
        if (ms < 100) ms = 100;
        if (ms > 30000) ms = 30000;
        to.QuadPart = -(LONGLONG)ms * 10000LL;

        wt = KeWaitForMultipleObjects(nWaits, waits, WaitAny, Executive, KernelMode, FALSE, &to, NULL);
        if (wt == STATUS_WAIT_0 || InterlockedCompareExchange(&g_RbFlt.Unloading, 0, 0) != 0) {
            break;
        }
        if (g_RbFlt.LowMemEvent && KeReadStateEvent(g_RbFlt.LowMemEvent)) {
            InterlockedExchange(&g_RbFlt.LowMemActive, 1);
            if (g_RbFlt.Engine) {
                rb_stats st;
                rb_engine_flush(g_RbFlt.Engine, 1);
                RtlZeroMemory(&st, sizeof(st));
                /* [FIX 2026-12-06 338-compile] rb_engine_stats -> rb_engine_get_stats
                 * （cache.h:138 的真实名字；上游 338 用的是臆造名）。 */
                rb_engine_get_stats(g_RbFlt.Engine, &st);
                if (st.cur_bytes > (64u << 20)) {
                    /* [FIX 2026-12-06 338-compile] rb_engine_set_budget 在 cache.h 里
                     * 完全不存在（只有 rb_config.hard_limit 字段，无运行时调整 API）。
                     * 低内存时改用强制 flush 回收，效果等价于把缓存压到最小。 */
                    rb_engine_flush(g_RbFlt.Engine, 1);
                    InterlockedIncrement64(&g_RbFlt.LowMemTrims);
                }
            }
        } else {
            if (InterlockedExchange(&g_RbFlt.LowMemActive, 0) == 1 && g_RbFlt.Engine) {
                /* [FIX 2026-12-06 338-compile] rb_engine_set_budget 不存在。
                 * 预算在 rb_engine_create 时由 rb_config.max_bytes 决定，运行时无调整 API；
                 * 恢复路径无需操作（下一次 create 会用新的 max_bytes）。 */
            }
            if (g_RbFlt.Engine) {
                rb_engine_flush(g_RbFlt.Engine, 0);
            }
        }
    }
    /* [FIX 2026-12-06 338-compile] 删除 PsTerminateSystemThread(STATUS_SUCCESS)。
     * 理由：FSFilter 只包含 fltKernel.h -> ntifs.h（先定义 _NTIFS_）-> ntddk.h 跳过整块
     * （含 #include <wdm.h>），而 PsTerminateSystemThread 只在 wdm.h 里；
     * 若强行先包含 wdm.h 又会撞 ntifs.h:85 PEPROCESS 重定义（两头不能共存）。
     * 系统线程的 ThreadStart 函数返回本身就等价于线程退出，此调用是冗余的。 */
    return;
}

static NTSTATUS FLTAPI RbFltInstanceSetup(
    PCFLT_RELATED_OBJECTS FltObjects,
    FLT_INSTANCE_SETUP_FLAGS Flags,
    DEVICE_TYPE VolumeDeviceType,
    FLT_FILESYSTEM_TYPE VolumeFilesystemType)
{
    PRB_FLT_INSTANCE_CTX ictx = NULL;
    NTSTATUS st;
    UNREFERENCED_PARAMETER(Flags);

    if (VolumeDeviceType != FILE_DEVICE_DISK_FILE_SYSTEM) {
        return STATUS_FLT_DO_NOT_ATTACH;
    }
    if (VolumeFilesystemType != FLT_FSTYPE_NTFS &&
        VolumeFilesystemType != FLT_FSTYPE_REFS &&
        VolumeFilesystemType != FLT_FSTYPE_EXFAT) {
        return STATUS_FLT_DO_NOT_ATTACH;
    }

    st = FltAllocateContext(g_RbFlt.Filter, FLT_INSTANCE_CONTEXT,
                            sizeof(RB_FLT_INSTANCE_CTX), NonPagedPoolNx,
                            (PFLT_CONTEXT *)&ictx);
    if (!NT_SUCCESS(st) || !ictx) {
        return STATUS_FLT_DO_NOT_ATTACH;
    }
    RtlZeroMemory(ictx, sizeof(*ictx));
    ictx->Instance     = FltObjects->Instance;
    ictx->VolumeId     = (ULONG64)(ULONG_PTR)FltObjects->Volume;
    ictx->ReadEnabled  = g_RbFlt.ReadEnabledDefault;
    ictx->WriteEnabled = g_RbFlt.WriteEnabledDefault;
    ictx->WriteBack    = g_RbFlt.WriteBackDefault;

    st = FltSetInstanceContext(FltObjects->Instance, FLT_SET_CONTEXT_KEEP_IF_EXISTS,
                               ictx, NULL);
    FltReleaseContext(ictx);
    return NT_SUCCESS(st) ? STATUS_SUCCESS : STATUS_FLT_DO_NOT_ATTACH;
}

static NTSTATUS FLTAPI RbFltInstanceQueryTeardown(
    PCFLT_RELATED_OBJECTS FltObjects,
    FLT_INSTANCE_QUERY_TEARDOWN_FLAGS Flags)
{
    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(Flags);
    return STATUS_SUCCESS;
}

static VOID FLTAPI RbFltInstanceTeardownStart(
    PCFLT_RELATED_OBJECTS FltObjects,
    FLT_INSTANCE_TEARDOWN_FLAGS Flags)
{
    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(Flags);
    if (g_RbFlt.Engine) {
        rb_engine_flush(g_RbFlt.Engine, 1);
    }
}

static NTSTATUS FLTAPI RbFltUnload(FLT_FILTER_UNLOAD_FLAGS Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    InterlockedExchange(&g_RbFlt.Unloading, 1);

    KeSetEvent(&g_RbFlt.FlushStop, IO_NO_INCREMENT, FALSE);
    if (g_RbFlt.FlushThread) {
        KeWaitForSingleObject(g_RbFlt.FlushThread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(g_RbFlt.FlushThread);
        g_RbFlt.FlushThread = NULL;
    }
    RbFltCloseLowMemEvent();

    RbFltPortShutdown();

    if (g_RbFlt.Engine) {
        rb_engine_flush(g_RbFlt.Engine, 1);
    }
    if (g_RbFlt.Filter) {
        FltUnregisterFilter(g_RbFlt.Filter);
        g_RbFlt.Filter = NULL;
    }
    RbFltL2Shutdown();
    if (g_RbFlt.Engine) {
        rb_engine_destroy(g_RbFlt.Engine);
        g_RbFlt.Engine = NULL;
    }
    ExDeleteNPagedLookasideList(&g_RbFlt.FastIoBufLa);
    ExDeleteNPagedLookasideList(&g_RbFlt.FillCtxLa);
    return STATUS_SUCCESS;
}

static const FLT_CONTEXT_REGISTRATION g_FltContexts[] = {
    { FLT_INSTANCE_CONTEXT, 0, RbFltInstanceCtxCleanup,
      sizeof(RB_FLT_INSTANCE_CTX), RB_FLT_POOL_TAG, NULL, NULL, NULL },
    { FLT_STREAM_CONTEXT, 0, RbFltStreamCtxCleanup,
      sizeof(RB_FLT_STREAM_CTX), RB_FLT_POOL_TAG, NULL, NULL, NULL },
    { FLT_CONTEXT_END }
};

static const FLT_OPERATION_REGISTRATION g_FltCallbacks[] = {
    { IRP_MJ_CREATE, 0, RbFltPreCreate, RbFltPostCreate },
    { IRP_MJ_READ, 0, RbFltPreRead, RbFltPostRead },
    { IRP_MJ_WRITE, 0, RbFltPreWrite, NULL },
    { IRP_MJ_FLUSH_BUFFERS, 0, RbFltPreFlush, NULL },
    { IRP_MJ_SET_INFORMATION, 0, RbFltPreSetInfo, RbFltPostSetInfo },
    { IRP_MJ_FILE_SYSTEM_CONTROL, 0, RbFltPreFsctl, NULL },
    { IRP_MJ_ACQUIRE_FOR_SECTION_SYNCHRONIZATION, 0, RbFltPreAcquireSectionSync, NULL },
    { IRP_MJ_CLEANUP, 0, RbFltPreCleanup, NULL },
    { IRP_MJ_OPERATION_END }
};

static const FLT_REGISTRATION g_FltRegistration = {
    sizeof(FLT_REGISTRATION),
    FLT_REGISTRATION_VERSION,
    0,
    g_FltContexts,
    g_FltCallbacks,
    RbFltUnload,
    RbFltInstanceSetup,
    RbFltInstanceQueryTeardown,
    RbFltInstanceTeardownStart,
    NULL,
    NULL,
    NULL,
    NULL
};

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    NTSTATUS st;
    /* [FIX 2026-12-06 338-compile] rb_engine_cfg -> rb_config（cache.h:73 的真实类型）。 */
    rb_config ecfg;
    HANDLE th = NULL;
    UNREFERENCED_PARAMETER(RegistryPath);

    RtlZeroMemory(&g_RbFlt, sizeof(g_RbFlt));
    g_RbFlt.CacheSizeMB         = 2048;
    g_RbFlt.BlockSize           = 4096;
    g_RbFlt.FlushIntervalMs     = 2000;
    g_RbFlt.WriteBackDefault    = FALSE;  /* 安全默认直写（R3 红线） */
    g_RbFlt.ReadEnabledDefault  = TRUE;
    g_RbFlt.WriteEnabledDefault = TRUE;
    g_RbFlt.PrefetchEnabled     = TRUE;
    g_RbFlt.L2Enabled           = FALSE;

    KeInitializeEvent(&g_RbFlt.FlushWake, SynchronizationEvent, FALSE);
    KeInitializeEvent(&g_RbFlt.FlushStop, NotificationEvent, FALSE);
    ExInitializeNPagedLookasideList(&g_RbFlt.FillCtxLa, NULL, NULL, 0,
                                    sizeof(RB_FLT_READ_FILL_CTX), RB_FLT_POOL_TAG, 0);
    ExInitializeNPagedLookasideList(&g_RbFlt.FastIoBufLa, NULL, NULL, 0,
                                    RB_FLT_FASTIO_MAX_LEN, RB_FLT_POOL_TAG, 0);
    RbFltOpenLowMemEvent();

    RtlZeroMemory(&ecfg, sizeof(ecfg));
    ecfg.max_bytes   = (rb_u64)g_RbFlt.CacheSizeMB << 20;
    ecfg.block_size  = g_RbFlt.BlockSize;
    ecfg.writeback   = RbFltWritebackCb;
    ecfg.readback    = RbFltReadbackCb;
    /* [FIX 2026-12-06 338-compile] rb_config 的字段名是 user_ctx，不是 cb_ctx。 */
    ecfg.user_ctx    = NULL;
    g_RbFlt.Engine   = rb_engine_create(&ecfg);
    if (!g_RbFlt.Engine) {
        RbFltCloseLowMemEvent();
        ExDeleteNPagedLookasideList(&g_RbFlt.FastIoBufLa);
        ExDeleteNPagedLookasideList(&g_RbFlt.FillCtxLa);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    /* [DIAG 2026-12-06] 二分法定位挂死点，B0 只留 Register+Start。
     * 若本版能加载 => 卡点在 L2Init / PortInit / 刷脏线程之一。 */
#if 1
    /* [DIAG 2026-12-06] B2 = B0 + L2Init + PortInit，线程仍关。 */
    (void)RbFltL2Init(NULL, (ULONG64)RB_FLT_L2_INDEX_SLOTS * RB_FLT_L2_BLOCK_SIZE);
#endif

    st = FltRegisterFilter(DriverObject, &g_FltRegistration, &g_RbFlt.Filter);
    if (!NT_SUCCESS(st)) {
        RbFltL2Shutdown();
        rb_engine_destroy(g_RbFlt.Engine);
        g_RbFlt.Engine = NULL;
        RbFltCloseLowMemEvent();
        ExDeleteNPagedLookasideList(&g_RbFlt.FastIoBufLa);
        ExDeleteNPagedLookasideList(&g_RbFlt.FillCtxLa);
        return st;
    }

#if 0
    /* [DIAG 2026-12-06] B2a = B0 + L2Init only. PortInit off to isolate. */
    st = RbFltPortInit();
    if (!NT_SUCCESS(st)) {
        FltUnregisterFilter(g_RbFlt.Filter);
        g_RbFlt.Filter = NULL;
        RbFltL2Shutdown();
        rb_engine_destroy(g_RbFlt.Engine);
        g_RbFlt.Engine = NULL;
        RbFltCloseLowMemEvent();
        ExDeleteNPagedLookasideList(&g_RbFlt.FastIoBufLa);
        ExDeleteNPagedLookasideList(&g_RbFlt.FillCtxLa);
        return st;
    }
#endif

#if 0
    /* [DIAG 2026-12-06] 刷脏线程已证实导致挂死（B1 卡死、关机都关不掉），B2 关闭。 */
    st = PsCreateSystemThread(&th, THREAD_ALL_ACCESS, NULL, NULL, NULL, RbFltFlushThreadProc, NULL);
    if (NT_SUCCESS(st)) {
        ObReferenceObjectByHandle(th, THREAD_ALL_ACCESS, *PsThreadType, KernelMode,
                                  (PVOID *)&g_RbFlt.FlushThread, NULL);
        ZwClose(th);
    }
#endif
    UNREFERENCED_PARAMETER(st);

    st = FltStartFiltering(g_RbFlt.Filter);
    if (!NT_SUCCESS(st)) {
        KeSetEvent(&g_RbFlt.FlushStop, IO_NO_INCREMENT, FALSE);
        if (g_RbFlt.FlushThread) {
            KeWaitForSingleObject(g_RbFlt.FlushThread, Executive, KernelMode, FALSE, NULL);
            ObDereferenceObject(g_RbFlt.FlushThread);
            g_RbFlt.FlushThread = NULL;
        }
        RbFltPortShutdown();
        FltUnregisterFilter(g_RbFlt.Filter);
        g_RbFlt.Filter = NULL;
        RbFltL2Shutdown();
        rb_engine_destroy(g_RbFlt.Engine);
        g_RbFlt.Engine = NULL;
        RbFltCloseLowMemEvent();
        ExDeleteNPagedLookasideList(&g_RbFlt.FastIoBufLa);
        ExDeleteNPagedLookasideList(&g_RbFlt.FillCtxLa);
        return st;
    }

    return STATUS_SUCCESS;
}

/* [FIX 2026-12-06 338-compile] RbFeatOnEvict 提供者。
 * cache.c:628 的空桩带 guard `#if RB_WIRED_L2_ON_EVICT && !defined(RB_KERNEL_BUILD)`，
 * 而 minifilter 定义了 RB_KERNEL_BUILD，所以空桩被排除、core 的淘汰路径成了未解析符号。
 * V11 卷过滤侧由 driver/rbfeat.c 提供真实实现；V12 这里给等价空桩
 * （L2 淘汰晋升由 rb_flt_l2.c 的 RbFltL2Promote 另行驱动，不依赖本回调）。 */
void RbFeatOnEvict(PVOID Ext, ULONG64 LbaBytes, ULONG Len, PVOID SrcVa, ULONG64 Hits)
{
    UNREFERENCED_PARAMETER(Ext);
    UNREFERENCED_PARAMETER(LbaBytes);
    UNREFERENCED_PARAMETER(Len);
    UNREFERENCED_PARAMETER(SrcVa);
    UNREFERENCED_PARAMETER(Hits);
}

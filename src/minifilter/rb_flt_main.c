/*
 * RAMBlockCache V12.2 FltMgr Minifilter — 驱动入口、低内存自动收缩、后台刷脏与端口接线
 */
#include "rb_flt_common.h"
#ifdef RB_V13_LAB
rb_u64 rb_v13_reclaim(rb_engine *engine);
C_ASSERT(RB_FLT_STREAM_LIMIT == 64);
#endif

RB_FLT_GLOB g_RbFlt = { 0 };
static HANDLE g_MaintenanceThread;

static VOID RbFltInitializeReadPools(VOID)
{
    static const struct {
        SIZE_T Size;
        ULONG Tag;
    } stages[] = {
        { RB_FLT_STAGE_SMALL, '4sBR' },
        { RB_FLT_STAGE_MEDIUM, 'MsBR' },
        { RB_FLT_FASTIO_MAX_LEN, 'LsBR' }
    };
    C_ASSERT(RTL_NUMBER_OF(stages) == RbFltStageCount);

    ExInitializeNPagedLookasideList(&g_RbFlt.FillCtxLa, NULL, NULL, 0,
                                   sizeof(RB_FLT_READ_FILL_CTX), RB_FLT_POOL_TAG, 0);
    for (ULONG index = 0; index < RbFltStageCount; ++index) {
        ExInitializeNPagedLookasideList(&g_RbFlt.ReadStageLa[index], NULL, NULL, 0,
                                       stages[index].Size, stages[index].Tag, 0);
    }
}

static VOID RbFltDeleteReadPools(VOID)
{
    for (ULONG index = 0; index < RbFltStageCount; ++index) {
        ExDeleteNPagedLookasideList(&g_RbFlt.ReadStageLa[index]);
    }
    ExDeleteNPagedLookasideList(&g_RbFlt.FillCtxLa);
}

typedef NTSTATUS (NTAPI *RB_FLT_CREATE_SYSTEM_THREAD)(
    PVOID IoObject, PHANDLE ThreadHandle, ACCESS_MASK DesiredAccess,
    POBJECT_ATTRIBUTES ObjectAttributes, HANDLE ProcessHandle,
    PCLIENT_ID ClientId, VOID (NTAPI *StartRoutine)(PVOID), PVOID StartContext);

/* Keep the baseline and the two initialization experiments independently reproducible. */
static BOOLEAN RbFltOptionEnabled(PUNICODE_STRING RegistryPath, PCWSTR Name)
{
    const ULONG required = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG);
    ULONG storage[(FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)) / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)storage;
    OBJECT_ATTRIBUTES oa;
    UNICODE_STRING name;
    HANDLE key;
    ULONG bytes;
    ULONG enabled = 0;
    NTSTATUS st;

    InitializeObjectAttributes(&oa, RegistryPath, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwOpenKey(&key, KEY_QUERY_VALUE, &oa);
    if (!NT_SUCCESS(st)) {
        return FALSE;
    }
    RtlInitUnicodeString(&name, Name);
    st = ZwQueryValueKey(key, &name, KeyValuePartialInformation, value, sizeof(storage), &bytes);
    ZwClose(key);
    if (NT_SUCCESS(st) && bytes >= required && value->Type == REG_DWORD &&
        value->DataLength == sizeof(enabled)) {
        RtlCopyMemory(&enabled, value->Data, sizeof(enabled));
    }
    return enabled == 1;
}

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

/* [FIX 2026-12-11] Sample the level-triggered low-memory event on a timer.
 * Waiting on the event itself makes the wait immediately succeed while low
 * memory persists, turning reclaim into a tight kernel loop. */
static VOID NTAPI RbFltMaintenanceThread(PVOID StartContext)
{
    LARGE_INTEGER interval;
    UNREFERENCED_PARAMETER(StartContext);

    interval.QuadPart = -(LONGLONG)g_RbFlt.FlushIntervalMs * 10000LL;
    while (KeWaitForSingleObject(&g_RbFlt.FlushStop, Executive, KernelMode,
                                FALSE, &interval) == STATUS_TIMEOUT) {
        if (KeReadStateEvent(g_RbFlt.LowMemEvent)) {
            if (InterlockedExchange(&g_RbFlt.LowMemActive, 1) == 0) {
                rb_engine_set_dynamic_limit(g_RbFlt.Engine,
                                            ((rb_u64)g_RbFlt.CacheSizeMB << 20) / 2);
            }
            if (rb_engine_apply_pressure(g_RbFlt.Engine, RB_PRESSURE_HIGH) != 0) {
                InterlockedIncrement64(&g_RbFlt.LowMemTrims);
            }
        } else if (InterlockedExchange(&g_RbFlt.LowMemActive, 0) != 0) {
            rb_engine_set_dynamic_limit(g_RbFlt.Engine, 0);
            rb_engine_apply_pressure(g_RbFlt.Engine, 0);
#ifdef RB_V13_LAB
        } else {
            rb_v13_reclaim(g_RbFlt.Engine);
#endif
        }
    }
}

static NTSTATUS RbFltStartMaintenance(PDRIVER_OBJECT DriverObject)
{
    NTSTATUS st;
    OBJECT_ATTRIBUTES oa;
    UNICODE_STRING routineName = RTL_CONSTANT_STRING(L"IoCreateSystemThread");
    RB_FLT_CREATE_SYSTEM_THREAD createThread =
        (RB_FLT_CREATE_SYSTEM_THREAD)MmGetSystemRoutineAddress(&routineName);

    if (!createThread) {
        return STATUS_NOT_SUPPORTED;
    }

    RbFltOpenLowMemEvent();
    if (!g_RbFlt.LowMemEvent) {
        return STATUS_NOT_FOUND;
    }
    InitializeObjectAttributes(&oa, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    st = createThread(DriverObject, &g_MaintenanceThread, SYNCHRONIZE,
                      &oa, NULL, NULL, RbFltMaintenanceThread, NULL);
    if (!NT_SUCCESS(st)) {
        RbFltCloseLowMemEvent();
    }
    return st;
}

static VOID RbFltStopMaintenance(VOID)
{
    if (g_MaintenanceThread) {
        KeSetEvent(&g_RbFlt.FlushStop, IO_NO_INCREMENT, FALSE);
        ZwWaitForSingleObject(g_MaintenanceThread, FALSE, NULL);
        ZwClose(g_MaintenanceThread);
        g_MaintenanceThread = NULL;
    }
    RbFltCloseLowMemEvent();
}

static NTSTATUS FLTAPI RbFltInstanceSetup(
    PCFLT_RELATED_OBJECTS FltObjects,
    FLT_INSTANCE_SETUP_FLAGS Flags,
    DEVICE_TYPE VolumeDeviceType,
    FLT_FILESYSTEM_TYPE VolumeFilesystemType)
{
    PRB_FLT_INSTANCE_CTX ictx = NULL;
    NTSTATUS st;
#ifdef RB_V13_LAB
    if (!FlagOn(Flags, FLTFL_INSTANCE_SETUP_MANUAL_ATTACHMENT)) {
        return STATUS_FLT_DO_NOT_ATTACH;
    }
#else
    UNREFERENCED_PARAMETER(Flags);
#endif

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

    RbFltStopMaintenance();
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
    RbFltDeleteReadPools();
    return STATUS_SUCCESS;
}

static const FLT_CONTEXT_REGISTRATION g_FltContexts[] = {
    { FLT_INSTANCE_CONTEXT, 0, RbFltInstanceCtxCleanup,
      sizeof(RB_FLT_INSTANCE_CTX), RB_FLT_POOL_TAG, NULL, NULL, NULL },
    { FLT_STREAM_CONTEXT, 0, RbFltStreamCtxCleanup,
      sizeof(RB_FLT_STREAM_CTX), RB_FLT_POOL_TAG, NULL, NULL, NULL },
    { FLT_CONTEXT_END }
};

static FLT_OPERATION_REGISTRATION g_FltCallbacks[] = {
    /* Admission inspects completed opens. Paging reads and writes pass through. */
    { IRP_MJ_CREATE, 0, NULL, RbFltPostCreate },
    { IRP_MJ_READ, FLTFL_OPERATION_REGISTRATION_SKIP_PAGING_IO, RbFltPreRead, RbFltPostRead },
    { IRP_MJ_WRITE, FLTFL_OPERATION_REGISTRATION_SKIP_PAGING_IO, RbFltPreWrite, NULL },
    { IRP_MJ_FLUSH_BUFFERS, 0, RbFltPreFlush, NULL },
    { IRP_MJ_SET_INFORMATION, 0, RbFltPreSetInfo, NULL },
    { IRP_MJ_LOCK_CONTROL, 0, RbFltPreLockControl, NULL },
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
    const BOOLEAN enableTelemetry = RbFltOptionEnabled(RegistryPath, L"EnableTelemetry");
    /* [FIX 2026-12-06 338-compile] rb_engine_cfg -> rb_config（cache.h:73 的真实类型）。 */
    rb_config ecfg;

    RtlZeroMemory(&g_RbFlt, sizeof(g_RbFlt));
    g_RbFlt.BlockSize           = 4096;
#ifdef RB_V13_LAB
    g_RbFlt.CacheSizeMB         = 128;
    g_RbFlt.FlushIntervalMs     = 500;
#else
    g_RbFlt.CacheSizeMB         = 2048;
    g_RbFlt.FlushIntervalMs     = 2000;
#endif
    g_RbFlt.WriteBackDefault    = FALSE;  /* 安全默认直写（R3 红线） */
    g_RbFlt.ReadEnabledDefault  = TRUE;
#ifdef RB_V13_LAB
    g_RbFlt.ReadOnlyVolumeLab = enableTelemetry &&
        RbFltOptionEnabled(RegistryPath, L"ReadOnlyVolumeLab");
#endif
    g_RbFlt.WriteEnabledDefault = FALSE;
    g_RbFlt.PrefetchEnabled     = FALSE;
    g_RbFlt.L2Enabled           = FALSE;

    KeInitializeEvent(&g_RbFlt.FlushStop, NotificationEvent, FALSE);
    RbFltInitializeReadPools();
    RtlZeroMemory(&ecfg, sizeof(ecfg));
    ecfg.max_bytes   = (rb_u64)g_RbFlt.CacheSizeMB << 20;
    ecfg.block_size  = g_RbFlt.BlockSize;
    ecfg.writeback   = RbFltWritebackCb;
    ecfg.readback    = RbFltReadbackCb;
    /* [FIX 2026-12-06 338-compile] rb_config 的字段名是 user_ctx，不是 cb_ctx。 */
    ecfg.user_ctx    = NULL;
    g_RbFlt.Engine   = rb_engine_create(&ecfg);
    if (!g_RbFlt.Engine) {
        RbFltDeleteReadPools();
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    /* [FIX 2026-12-13] Cached reads and Fast I/O cannot enter this L1. The
     * telemetry profile still sees their rejections for workload analysis. */
    if (!enableTelemetry) {
        for (PFLT_OPERATION_REGISTRATION callback = g_FltCallbacks;
             callback->MajorFunction != IRP_MJ_OPERATION_END; ++callback) {
            if (callback->MajorFunction == IRP_MJ_READ) {
                callback->Flags |= FLTFL_OPERATION_REGISTRATION_SKIP_CACHED_IO;
            }
        }
    }
    st = FltRegisterFilter(DriverObject, &g_FltRegistration, &g_RbFlt.Filter);
    if (!NT_SUCCESS(st)) {
        goto fail;
    }

    if (enableTelemetry) {
        st = RbFltPortInit();
        if (!NT_SUCCESS(st)) {
            goto fail;
        }
    }

#ifdef RB_V13_LAB
    /* The lab cache depends on periodic reclamation and pressure sampling. */
    {
#else
    if (RbFltOptionEnabled(RegistryPath, L"EnableMaintenance")) {
#endif
        st = RbFltStartMaintenance(DriverObject);
        if (!NT_SUCCESS(st)) {
            goto fail;
        }
    }

    st = FltStartFiltering(g_RbFlt.Filter);
    if (!NT_SUCCESS(st)) {
        goto fail;
    }
    return STATUS_SUCCESS;

fail:
    InterlockedExchange(&g_RbFlt.Unloading, 1);
    RbFltStopMaintenance();
    RbFltPortShutdown();
    if (g_RbFlt.Filter) {
        FltUnregisterFilter(g_RbFlt.Filter);
        g_RbFlt.Filter = NULL;
    }
    rb_engine_destroy(g_RbFlt.Engine);
    g_RbFlt.Engine = NULL;
    RbFltDeleteReadPools();
    return st;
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

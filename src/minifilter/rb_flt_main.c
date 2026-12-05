/*
 * RAMBlockCache V12 FltMgr Minifilter — 驱动入口、实例生命周期、端口与 L2 接线
 */
#include "rb_flt_common.h"

RB_FLT_GLOB g_RbFlt = { 0 };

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
    { IRP_MJ_CREATE,
      0,
      RbFltPreCreate,
      RbFltPostCreate },
    { IRP_MJ_READ,
      0,
      RbFltPreRead,
      RbFltPostRead },
    { IRP_MJ_WRITE,
      0,
      RbFltPreWrite,
      NULL },
    { IRP_MJ_FLUSH_BUFFERS,
      0,
      RbFltPreFlush,
      NULL },
    { IRP_MJ_SET_INFORMATION,
      0,
      RbFltPreSetInfo,
      RbFltPostSetInfo },
    { IRP_MJ_FILE_SYSTEM_CONTROL,
      0,
      RbFltPreFsctl,
      NULL },
    { IRP_MJ_ACQUIRE_FOR_SECTION_SYNCHRONIZATION,
      0,
      RbFltPreAcquireSectionSync,
      NULL },
    { IRP_MJ_CLEANUP,
      0,
      RbFltPreCleanup,
      NULL },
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
    rb_engine_cfg ecfg;
    UNREFERENCED_PARAMETER(RegistryPath);

    RtlZeroMemory(&g_RbFlt, sizeof(g_RbFlt));
    g_RbFlt.CacheSizeMB         = 2048;
    g_RbFlt.BlockSize           = 4096;
    g_RbFlt.WriteBackDefault    = FALSE;  /* 安全默认直写（R3 红线） */
    g_RbFlt.ReadEnabledDefault  = TRUE;
    g_RbFlt.WriteEnabledDefault = TRUE;
    g_RbFlt.L2Enabled           = FALSE;

    ExInitializeNPagedLookasideList(&g_RbFlt.FillCtxLa, NULL, NULL, 0,
                                    sizeof(RB_FLT_READ_FILL_CTX), RB_FLT_POOL_TAG, 0);

    RtlZeroMemory(&ecfg, sizeof(ecfg));
    ecfg.max_bytes   = (rb_u64)g_RbFlt.CacheSizeMB << 20;
    ecfg.block_size  = g_RbFlt.BlockSize;
    ecfg.writeback   = RbFltWritebackCb;
    ecfg.readback    = RbFltReadbackCb;
    ecfg.cb_ctx      = NULL;
    g_RbFlt.Engine   = rb_engine_create(&ecfg);
    if (!g_RbFlt.Engine) {
        ExDeleteNPagedLookasideList(&g_RbFlt.FillCtxLa);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    (void)RbFltL2Init(NULL, (ULONG64)RB_FLT_L2_INDEX_SLOTS * RB_FLT_L2_BLOCK_SIZE);

    st = FltRegisterFilter(DriverObject, &g_FltRegistration, &g_RbFlt.Filter);
    if (!NT_SUCCESS(st)) {
        RbFltL2Shutdown();
        rb_engine_destroy(g_RbFlt.Engine);
        g_RbFlt.Engine = NULL;
        ExDeleteNPagedLookasideList(&g_RbFlt.FillCtxLa);
        return st;
    }

    st = RbFltPortInit();
    if (!NT_SUCCESS(st)) {
        FltUnregisterFilter(g_RbFlt.Filter);
        g_RbFlt.Filter = NULL;
        RbFltL2Shutdown();
        rb_engine_destroy(g_RbFlt.Engine);
        g_RbFlt.Engine = NULL;
        ExDeleteNPagedLookasideList(&g_RbFlt.FillCtxLa);
        return st;
    }

    st = FltStartFiltering(g_RbFlt.Filter);
    if (!NT_SUCCESS(st)) {
        RbFltPortShutdown();
        FltUnregisterFilter(g_RbFlt.Filter);
        g_RbFlt.Filter = NULL;
        RbFltL2Shutdown();
        rb_engine_destroy(g_RbFlt.Engine);
        g_RbFlt.Engine = NULL;
        ExDeleteNPagedLookasideList(&g_RbFlt.FillCtxLa);
        return st;
    }

    return STATUS_SUCCESS;
}

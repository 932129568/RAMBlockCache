/*
 * RAMBlockCache V12.2 FltMgr Minifilter — 控制面通信端口（per-CPU 聚合遥测 + 在线收缩）
 */
#include "rb_flt_common.h"

static NTSTATUS FLTAPI RbFltPortConnect(
    PFLT_PORT ClientPort,
    PVOID ServerPortCookie,
    PVOID ConnectionContext,
    ULONG SizeOfContext,
    PVOID *ConnectionPortCookie)
{
    UNREFERENCED_PARAMETER(ServerPortCookie);
    UNREFERENCED_PARAMETER(ConnectionContext);
    UNREFERENCED_PARAMETER(SizeOfContext);

    if (ConnectionPortCookie) {
        *ConnectionPortCookie = NULL;
    }
    g_RbFlt.ClientPort = ClientPort;
    return STATUS_SUCCESS;
}

static VOID FLTAPI RbFltPortDisconnect(PVOID ConnectionCookie)
{
    UNREFERENCED_PARAMETER(ConnectionCookie);
    /* [FIX 2026-12-11] Release the kernel-side client handle in the
     * Filter Manager disconnect callback. MaxConnections is one. */
    FltCloseClientPort(g_RbFlt.Filter, &g_RbFlt.ClientPort);
}

static NTSTATUS FLTAPI RbFltPortMessage(
    PVOID PortCookie,
    PVOID InputBuffer,
    ULONG InputBufferLength,
    PVOID OutputBuffer,
    ULONG OutputBufferLength,
    PULONG ReturnOutputBufferLength)
{
    RB_FLT_PORT_MSG reply;
    ULONG command;
    ULONG i;
    UNREFERENCED_PARAMETER(PortCookie);

    if (!ReturnOutputBufferLength) {
        return STATUS_INVALID_PARAMETER;
    }
    *ReturnOutputBufferLength = 0;
    if (InterlockedCompareExchange(&g_RbFlt.Unloading, 0, 0) != 0) {
        return STATUS_FLT_DELETING_OBJECT;
    }
    if (!InputBuffer || InputBufferLength < sizeof(RB_FLT_PORT_MSG)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!OutputBuffer || OutputBufferLength < sizeof(reply)) {
        return STATUS_BUFFER_TOO_SMALL;
    }

    /* The port's buffers belong to the caller and may be unaligned or alias. */
    __try {
        RtlCopyMemory(&command, InputBuffer, sizeof(command));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }

    RtlZeroMemory(&reply, sizeof(reply));
    reply.Command = command;
    switch (command) {
    case RB_FLT_CMD_GET_STATS:
        if (g_RbFlt.Engine) {
            rb_stats st;
            RtlZeroMemory(&st, sizeof(st));
            /* [FIX 2026-12-06 338-compile] rb_engine_stats -> rb_engine_get_stats。 */
            rb_engine_get_stats(g_RbFlt.Engine, &st);
            reply.u.Stats.WriteReq   = st.write_req;
            reply.u.Stats.DirtyBytes = st.dirty_bytes;
            reply.u.Stats.CacheBytes = st.cur_bytes;
        }
        for (i = 0; i < RB_FLT_MAX_CPUS; i++) {
            reply.u.Stats.FastIoHits     += (ULONG64)g_RbFlt.CpuSlots[i].FastIoHits;
            reply.u.Stats.L2Hits         += (ULONG64)g_RbFlt.CpuSlots[i].L2Hits;
            reply.u.Stats.PrefetchIssued += (ULONG64)g_RbFlt.CpuSlots[i].PrefetchIssued;
            reply.u.Stats.ReadHit += (ULONG64)InterlockedCompareExchange64(&g_RbFlt.CpuSlots[i].L1Hits, 0, 0);
            reply.u.Stats.ReadReq += (ULONG64)InterlockedCompareExchange64(&g_RbFlt.CpuSlots[i].ReadRequests, 0, 0);
            reply.u.Stats.ReadHitBytes += (ULONG64)InterlockedCompareExchange64(&g_RbFlt.CpuSlots[i].L1HitBytes, 0, 0);
        }
        reply.u.Stats.L2Promotes      = (ULONG64)InterlockedCompareExchange64(&g_RbFlt.L2Promotes, 0, 0);
        reply.u.Stats.VdlPassthroughs = (ULONG64)InterlockedCompareExchange64(&g_RbFlt.VdlPassthroughs, 0, 0);
        reply.u.Stats.LowMemTrims     = (ULONG64)InterlockedCompareExchange64(&g_RbFlt.LowMemTrims, 0, 0);
        reply.Status = (ULONG)STATUS_SUCCESS;
        break;

    case RB_FLT_CMD_GET_CONFIG:
        reply.u.Config.Version = RB_FLT_PACKAGE_VERSION;
        reply.u.Config.CacheSizeMB      = g_RbFlt.CacheSizeMB;
        reply.u.Config.BlockSize        = g_RbFlt.BlockSize;
        reply.u.Config.WriteBackDefault = g_RbFlt.WriteBackDefault ? 1u : 0u;
        reply.u.Config.L2Enabled        = g_RbFlt.L2Enabled ? 1u : 0u;
        reply.u.Config.ReadEnabled      = g_RbFlt.ReadEnabledDefault ? 1u : 0u;
        reply.u.Config.WriteEnabled     = g_RbFlt.WriteEnabledDefault ? 1u : 0u;
        reply.u.Config.PrefetchEnabled  = g_RbFlt.PrefetchEnabled ? 1u : 0u;
        reply.u.Config.FlushIntervalMs  = g_RbFlt.FlushIntervalMs;
        reply.Status = (ULONG)STATUS_SUCCESS;
        break;

    case RB_FLT_CMD_GET_ADMISSION:
        for (i = 0; i < RbFltDiagCount; i++) {
            reply.u.Admission[i] = (ULONG64)InterlockedCompareExchange64(
                &g_RbFlt.Admission[i], 0, 0);
        }
#ifdef RB_V13_LAB
        reply.u.Admission[RbFltDiagStreamsNow] = (ULONG64)ReadAcquire(&g_RbFlt.ReadStreams);
        reply.u.Admission[RbFltDiagFillBytesNow] = (ULONG64)ReadAcquire(&g_RbFlt.FillInFlightBytes);
        reply.u.Admission[RbFltDiagOwnedPinsNow] = (ULONG64)ReadAcquire(&g_RbFlt.OwnedPins);
#endif
        reply.Status = STATUS_SUCCESS;
        break;

    case RB_FLT_CMD_SET_CONFIG:
    case RB_FLT_CMD_FLUSH_ALL:
    case RB_FLT_CMD_SET_EXCL:
    case RB_FLT_CMD_SHRINK:
        reply.Status = (ULONG)STATUS_NOT_SUPPORTED;
        break;

    default:
        reply.Status = (ULONG)STATUS_INVALID_DEVICE_REQUEST;
        break;
    }

    __try {
        RtlCopyMemory(OutputBuffer, &reply, sizeof(reply));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
    *ReturnOutputBufferLength = sizeof(reply);
    return STATUS_SUCCESS;
}

NTSTATUS RbFltPortInit(VOID)
{
    UNICODE_STRING portName;
    OBJECT_ATTRIBUTES oa;
    PSECURITY_DESCRIPTOR sd = NULL;
    NTSTATUS st;

    st = FltBuildDefaultSecurityDescriptor(&sd, FLT_PORT_ALL_ACCESS);
    if (!NT_SUCCESS(st)) {
        return st;
    }

    RtlInitUnicodeString(&portName, RB_FLT_PORT_NAME);
    InitializeObjectAttributes(&oa, &portName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL, sd);

    st = FltCreateCommunicationPort(g_RbFlt.Filter,
                                    &g_RbFlt.ServerPort,
                                    &oa,
                                    NULL,
                                    RbFltPortConnect,
                                    RbFltPortDisconnect,
                                    RbFltPortMessage,
                                    1);
    FltFreeSecurityDescriptor(sd);
    return st;
}

VOID RbFltPortShutdown(VOID)
{
    if (g_RbFlt.ServerPort) {
        FltCloseCommunicationPort(g_RbFlt.ServerPort);
        g_RbFlt.ServerPort = NULL;
    }
}

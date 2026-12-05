/*
 * RAMBlockCache V12 FltMgr Minifilter — 控制面通信端口（\RAMBlockCacheFltPort）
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
    if (g_RbFlt.ClientPort) {
        FltCloseClientPort(g_RbFlt.Filter, &g_RbFlt.ClientPort);
        g_RbFlt.ClientPort = NULL;
    }
}

static NTSTATUS FLTAPI RbFltPortMessage(
    PVOID PortCookie,
    PVOID InputBuffer,
    ULONG InputBufferLength,
    PVOID OutputBuffer,
    ULONG OutputBufferLength,
    PULONG ReturnOutputBufferLength)
{
    PRB_FLT_PORT_MSG inMsg;
    PRB_FLT_PORT_MSG outMsg;
    UNREFERENCED_PARAMETER(PortCookie);

    if (!InputBuffer || InputBufferLength < sizeof(RB_FLT_PORT_MSG)) {
        return STATUS_INVALID_PARAMETER;
    }
    inMsg = (PRB_FLT_PORT_MSG)InputBuffer;
    if (!OutputBuffer || OutputBufferLength < sizeof(RB_FLT_PORT_MSG)) {
        return STATUS_BUFFER_TOO_SMALL;
    }
    outMsg = (PRB_FLT_PORT_MSG)OutputBuffer;
    RtlZeroMemory(outMsg, sizeof(*outMsg));
    outMsg->Command = inMsg->Command;

    switch (inMsg->Command) {
    case RB_FLT_CMD_GET_STATS:
        if (g_RbFlt.Engine) {
            rb_stats st;
            RtlZeroMemory(&st, sizeof(st));
            rb_engine_stats(g_RbFlt.Engine, &st);
            outMsg->u.Stats.ReadReq    = st.read_req;
            outMsg->u.Stats.ReadHit    = st.read_hit;
            outMsg->u.Stats.WriteReq   = st.write_req;
            outMsg->u.Stats.DirtyBytes = st.dirty_bytes;
            outMsg->u.Stats.CacheBytes = st.cur_bytes;
        }
        outMsg->u.Stats.L2Hits          = (ULONG64)InterlockedCompareExchange64(&g_RbFlt.L2Hits, 0, 0);
        outMsg->u.Stats.L2Promotes      = (ULONG64)InterlockedCompareExchange64(&g_RbFlt.L2Promotes, 0, 0);
        outMsg->u.Stats.VdlPassthroughs = (ULONG64)InterlockedCompareExchange64(&g_RbFlt.VdlPassthroughs, 0, 0);
        outMsg->Status = (ULONG)STATUS_SUCCESS;
        break;

    case RB_FLT_CMD_GET_CONFIG:
        outMsg->u.Config.Version          = RB_VERSION_PACKED;
        outMsg->u.Config.CacheSizeMB      = g_RbFlt.CacheSizeMB;
        outMsg->u.Config.BlockSize        = g_RbFlt.BlockSize;
        outMsg->u.Config.WriteBackDefault = g_RbFlt.WriteBackDefault ? 1u : 0u;
        outMsg->u.Config.L2Enabled        = g_RbFlt.L2Enabled ? 1u : 0u;
        outMsg->u.Config.ReadEnabled      = g_RbFlt.ReadEnabledDefault ? 1u : 0u;
        outMsg->u.Config.WriteEnabled     = g_RbFlt.WriteEnabledDefault ? 1u : 0u;
        outMsg->Status = (ULONG)STATUS_SUCCESS;
        break;

    case RB_FLT_CMD_SET_CONFIG:
        g_RbFlt.WriteBackDefault    = (inMsg->u.Config.WriteBackDefault != 0);
        g_RbFlt.L2Enabled           = (inMsg->u.Config.L2Enabled != 0);
        g_RbFlt.ReadEnabledDefault  = (inMsg->u.Config.ReadEnabled != 0);
        g_RbFlt.WriteEnabledDefault = (inMsg->u.Config.WriteEnabled != 0);
        outMsg->Status = (ULONG)STATUS_SUCCESS;
        break;

    case RB_FLT_CMD_FLUSH_ALL:
        if (g_RbFlt.Engine) {
            rb_engine_flush(g_RbFlt.Engine, 1);
        }
        outMsg->Status = (ULONG)STATUS_SUCCESS;
        break;

    default:
        outMsg->Status = (ULONG)STATUS_INVALID_DEVICE_REQUEST;
        break;
    }

    if (ReturnOutputBufferLength) {
        *ReturnOutputBufferLength = sizeof(RB_FLT_PORT_MSG);
    }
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
                                    8);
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

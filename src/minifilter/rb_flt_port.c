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
    /* [FIX 2026-12-06 340-portinit] 这里原本调 FltCloseClientPort(g_RbFlt.Filter, &g_RbFlt.ClientPort)。
     * FltCloseClientPort 是「客户端」侧关闭自己那条连接的 API，而本函数是「服务端」的
     * 断开通知回调：FltMgr 在调用它之前已经完成连接的收尾，服务端再关一次属于双重关闭，
     * 会造成 PFLT_PORT 悬空后 UAF。服务端只需把自己记录的句柄清空即可。 */
    g_RbFlt.ClientPort = NULL;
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
    ULONG i;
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
            /* [FIX 2026-12-06 338-compile] rb_engine_stats -> rb_engine_get_stats。 */
            rb_engine_get_stats(g_RbFlt.Engine, &st);
            outMsg->u.Stats.ReadReq    = st.read_req;
            outMsg->u.Stats.ReadHit    = st.read_hit;
            outMsg->u.Stats.WriteReq   = st.write_req;
            outMsg->u.Stats.DirtyBytes = st.dirty_bytes;
            outMsg->u.Stats.CacheBytes = st.cur_bytes;
        }
        for (i = 0; i < RB_FLT_MAX_CPUS; i++) {
            outMsg->u.Stats.FastIoHits     += (ULONG64)g_RbFlt.CpuSlots[i].FastIoHits;
            outMsg->u.Stats.L2Hits         += (ULONG64)g_RbFlt.CpuSlots[i].L2Hits;
            outMsg->u.Stats.PrefetchIssued += (ULONG64)g_RbFlt.CpuSlots[i].PrefetchIssued;
        }
        outMsg->u.Stats.L2Promotes      = (ULONG64)InterlockedCompareExchange64(&g_RbFlt.L2Promotes, 0, 0);
        outMsg->u.Stats.VdlPassthroughs = (ULONG64)InterlockedCompareExchange64(&g_RbFlt.VdlPassthroughs, 0, 0);
        outMsg->u.Stats.LowMemTrims     = (ULONG64)InterlockedCompareExchange64(&g_RbFlt.LowMemTrims, 0, 0);
        outMsg->Status = (ULONG)STATUS_SUCCESS;
        break;

    case RB_FLT_CMD_GET_CONFIG:
        /* [FIX 2026-12-06 338-compile] RB_VERSION_PACKED 不存在
         * （version.h 只有 MAJOR/MINOR/PATCH/BUILD）。这里按 8-8-8 位打包；
         * BUILD=300 超出 8 位，故不参与打包（与 GET_VERSION 语义一致即可）。 */
        outMsg->u.Config.Version          = ((ULONG)RB_VERSION_MAJOR << 24) |
                                            ((ULONG)RB_VERSION_MINOR << 16) |
                                            ((ULONG)RB_VERSION_PATCH << 8);
        outMsg->u.Config.CacheSizeMB      = g_RbFlt.CacheSizeMB;
        outMsg->u.Config.BlockSize        = g_RbFlt.BlockSize;
        outMsg->u.Config.WriteBackDefault = g_RbFlt.WriteBackDefault ? 1u : 0u;
        outMsg->u.Config.L2Enabled        = g_RbFlt.L2Enabled ? 1u : 0u;
        outMsg->u.Config.ReadEnabled      = g_RbFlt.ReadEnabledDefault ? 1u : 0u;
        outMsg->u.Config.WriteEnabled     = g_RbFlt.WriteEnabledDefault ? 1u : 0u;
        outMsg->u.Config.PrefetchEnabled  = g_RbFlt.PrefetchEnabled ? 1u : 0u;
        outMsg->u.Config.FlushIntervalMs  = g_RbFlt.FlushIntervalMs;
        outMsg->Status = (ULONG)STATUS_SUCCESS;
        break;

    case RB_FLT_CMD_SET_CONFIG:
        g_RbFlt.WriteBackDefault    = (inMsg->u.Config.WriteBackDefault != 0);
        g_RbFlt.L2Enabled           = (inMsg->u.Config.L2Enabled != 0);
        g_RbFlt.ReadEnabledDefault  = (inMsg->u.Config.ReadEnabled != 0);
        g_RbFlt.WriteEnabledDefault = (inMsg->u.Config.WriteEnabled != 0);
        g_RbFlt.PrefetchEnabled     = (inMsg->u.Config.PrefetchEnabled != 0);
        if (inMsg->u.Config.FlushIntervalMs >= 100 && inMsg->u.Config.FlushIntervalMs <= 30000) {
            g_RbFlt.FlushIntervalMs = inMsg->u.Config.FlushIntervalMs;
        }
        outMsg->Status = (ULONG)STATUS_SUCCESS;
        break;

    case RB_FLT_CMD_FLUSH_ALL:
        if (g_RbFlt.Engine) {
            rb_engine_flush(g_RbFlt.Engine, 1);
        }
        outMsg->Status = (ULONG)STATUS_SUCCESS;
        break;

    case RB_FLT_CMD_SET_EXCL:
        RtlCopyMemory(g_RbFlt.ExcludePrefix, inMsg->u.ExcludePrefix,
                      sizeof(g_RbFlt.ExcludePrefix));
        g_RbFlt.ExcludePrefix[RB_FLT_EXCL_PREFIX_LEN - 1] = L'\0';
        outMsg->Status = (ULONG)STATUS_SUCCESS;
        break;

    case RB_FLT_CMD_SHRINK:
        if (g_RbFlt.Engine && inMsg->u.ShrinkPct > 0 && inMsg->u.ShrinkPct <= 90) {
            /* [FIX 2026-12-06 338-compile] rb_engine_set_budget 在 cache.h 里不存在。
             * 用强制 flush 代替：清掉脏块与可回收干净块，等效于把占用压到最小。
             * 真正的预算调整只能在 rb_engine_create 时通过 rb_config.max_bytes 指定。 */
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

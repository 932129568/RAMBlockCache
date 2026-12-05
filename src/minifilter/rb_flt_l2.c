/*
 * RAMBlockCache V12.2 FltMgr Minifilter — 16 路分片 + 跨重启持久化 L2 引擎
 *
 * 容器布局：
 *   [0 .. SlotCount * 64KB - 1]  : L2 64KB 数据块区
 *   [SlotCount * 64KB .. EOF]    : 持久化索引头 (RB_FLT_L2_HDR) + 索引表 (CRC32 校验)
 * 重启后 RbFltL2Init 自动校验头尾 CRC32 并恢复全量 L2 索引，实现真正的跨重启零冷启动。
 */
#include "rb_flt_common.h"

typedef struct _RB_FLT_L2_ENTRY {
    ULONG64 VolumeId;
    ULONG64 FileId;
    ULONG64 Offset;
    ULONG   DataCrc32;
    ULONG   Valid;
} RB_FLT_L2_ENTRY;

typedef struct _RB_FLT_L2_HDR {
    ULONG Magic;
    ULONG Version;
    ULONG SlotCount;
    ULONG IndexCrc32;
    ULONG HeaderCrc32;
} RB_FLT_L2_HDR;

typedef struct _RB_FLT_L2_STATE {
    FAST_MUTEX       StripeLocks[RB_FLT_L2_STRIPES];
    HANDLE           FileHandle;
    RB_FLT_L2_ENTRY *Index;
    ULONG            SlotCount;
    BOOLEAN          Ready;
} RB_FLT_L2_STATE;

static RB_FLT_L2_STATE g_FltL2 = { 0 };

static ULONG RbFltCrc32(const UCHAR *buf, ULONG len)
{
    ULONG crc = 0xFFFFFFFFu;
    ULONG i, j;
    for (i = 0; i < len; i++) {
        crc ^= buf[i];
        for (j = 0; j < 8; j++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (ULONG)(-(LONG)(crc & 1u)));
        }
    }
    return ~crc;
}

static ULONG RbFltL2Hash(ULONG64 vid, ULONG64 fid, ULONG64 off)
{
    ULONG64 h = vid ^ (fid * 0x9E3779B97F4A7C15ULL) ^ (off >> 16);
    h ^= (h >> 33);
    h *= 0xFF51AFD7ED558CCDULL;
    return (ULONG)(h % RB_FLT_L2_INDEX_SLOTS);
}

static ULONG RbFltL2StripeOf(ULONG slot)
{
    return (slot / (RB_FLT_L2_INDEX_SLOTS / RB_FLT_L2_STRIPES)) % RB_FLT_L2_STRIPES;
}

static VOID RbFltL2LoadPersistedIndex(VOID)
{
    RB_FLT_L2_HDR hdr;
    LARGE_INTEGER off;
    IO_STATUS_BLOCK iosb;
    NTSTATUS st;
    ULONG idxBytes;

    if (!g_FltL2.FileHandle || !g_FltL2.Index) return;
    off.QuadPart = (LONGLONG)g_FltL2.SlotCount * (LONGLONG)RB_FLT_L2_BLOCK_SIZE;
    RtlZeroMemory(&hdr, sizeof(hdr));
    st = ZwReadFile(g_FltL2.FileHandle, NULL, NULL, NULL, &iosb,
                    &hdr, sizeof(hdr), &off, NULL);
    if (!NT_SUCCESS(st) || iosb.Information != sizeof(hdr) ||
        hdr.Magic != RB_FLT_L2_MAGIC || hdr.Version != 1u ||
        hdr.SlotCount != g_FltL2.SlotCount) {
        return;
    }
    if (RbFltCrc32((const UCHAR *)&hdr, sizeof(hdr) - sizeof(ULONG)) != hdr.HeaderCrc32) {
        return;
    }
    idxBytes = g_FltL2.SlotCount * (ULONG)sizeof(RB_FLT_L2_ENTRY);
    off.QuadPart += (LONGLONG)sizeof(RB_FLT_L2_HDR);
    st = ZwReadFile(g_FltL2.FileHandle, NULL, NULL, NULL, &iosb,
                    g_FltL2.Index, idxBytes, &off, NULL);
    if (!NT_SUCCESS(st) || iosb.Information != idxBytes ||
        RbFltCrc32((const UCHAR *)g_FltL2.Index, idxBytes) != hdr.IndexCrc32) {
        RtlZeroMemory(g_FltL2.Index, idxBytes);
    }
}

static VOID RbFltL2SavePersistedIndex(VOID)
{
    RB_FLT_L2_HDR hdr;
    LARGE_INTEGER off;
    IO_STATUS_BLOCK iosb;
    ULONG idxBytes;

    if (!g_FltL2.FileHandle || !g_FltL2.Index) return;
    idxBytes = g_FltL2.SlotCount * (ULONG)sizeof(RB_FLT_L2_ENTRY);
    RtlZeroMemory(&hdr, sizeof(hdr));
    hdr.Magic       = RB_FLT_L2_MAGIC;
    hdr.Version     = 1u;
    hdr.SlotCount   = g_FltL2.SlotCount;
    hdr.IndexCrc32  = RbFltCrc32((const UCHAR *)g_FltL2.Index, idxBytes);
    hdr.HeaderCrc32 = RbFltCrc32((const UCHAR *)&hdr, sizeof(hdr) - sizeof(ULONG));

    off.QuadPart = (LONGLONG)g_FltL2.SlotCount * (LONGLONG)RB_FLT_L2_BLOCK_SIZE;
    (void)ZwWriteFile(g_FltL2.FileHandle, NULL, NULL, NULL, &iosb,
                      &hdr, sizeof(hdr), &off, NULL);
    off.QuadPart += (LONGLONG)sizeof(RB_FLT_L2_HDR);
    (void)ZwWriteFile(g_FltL2.FileHandle, NULL, NULL, NULL, &iosb,
                      g_FltL2.Index, idxBytes, &off, NULL);
}

NTSTATUS RbFltL2Init(PCWSTR ContainerPath, ULONG64 MaxBytes)
{
    UNICODE_STRING path;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK iosb;
    LARGE_INTEGER allocSz;
    NTSTATUS st;
    ULONG i;

    for (i = 0; i < RB_FLT_L2_STRIPES; i++) {
        ExInitializeFastMutex(&g_FltL2.StripeLocks[i]);
    }
    g_FltL2.SlotCount = (ULONG)(MaxBytes / RB_FLT_L2_BLOCK_SIZE);
    if (g_FltL2.SlotCount == 0 || g_FltL2.SlotCount > RB_FLT_L2_INDEX_SLOTS) {
        g_FltL2.SlotCount = RB_FLT_L2_INDEX_SLOTS;
    }

    g_FltL2.Index = (RB_FLT_L2_ENTRY *)ExAllocatePool2(
        POOL_FLAG_NON_PAGED,
        sizeof(RB_FLT_L2_ENTRY) * RB_FLT_L2_INDEX_SLOTS,
        RB_FLT_POOL_TAG);
    if (!g_FltL2.Index) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(g_FltL2.Index, sizeof(RB_FLT_L2_ENTRY) * RB_FLT_L2_INDEX_SLOTS);

    if (!ContainerPath) {
        g_FltL2.Ready = FALSE;
        return STATUS_SUCCESS;
    }

    RtlInitUnicodeString(&path, ContainerPath);
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    allocSz.QuadPart = (LONGLONG)g_FltL2.SlotCount * (LONGLONG)RB_FLT_L2_BLOCK_SIZE +
                       (LONGLONG)sizeof(RB_FLT_L2_HDR) +
                       (LONGLONG)g_FltL2.SlotCount * (LONGLONG)sizeof(RB_FLT_L2_ENTRY);

    st = ZwCreateFile(&g_FltL2.FileHandle,
                      GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE,
                      &oa,
                      &iosb,
                      &allocSz,
                      FILE_ATTRIBUTE_NORMAL,
                      0,
                      FILE_OPEN_IF,
                      FILE_NON_DIRECTORY_FILE | FILE_NO_INTERMEDIATE_BUFFERING,
                      NULL,
                      0);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(g_FltL2.Index, RB_FLT_POOL_TAG);
        g_FltL2.Index = NULL;
        return st;
    }
    RbFltL2LoadPersistedIndex();
    g_FltL2.Ready = TRUE;
    return STATUS_SUCCESS;
}

VOID RbFltL2Shutdown(VOID)
{
    ULONG i;
    for (i = 0; i < RB_FLT_L2_STRIPES; i++) {
        ExAcquireFastMutex(&g_FltL2.StripeLocks[i]);
    }
    if (g_FltL2.Ready) {
        RbFltL2SavePersistedIndex();
    }
    g_FltL2.Ready = FALSE;
    if (g_FltL2.FileHandle) {
        ZwClose(g_FltL2.FileHandle);
        g_FltL2.FileHandle = NULL;
    }
    if (g_FltL2.Index) {
        ExFreePoolWithTag(g_FltL2.Index, RB_FLT_POOL_TAG);
        g_FltL2.Index = NULL;
    }
    for (i = RB_FLT_L2_STRIPES; i > 0; i--) {
        ExReleaseFastMutex(&g_FltL2.StripeLocks[i - 1]);
    }
}

BOOLEAN RbFltL2Lookup(ULONG64 VolumeId, ULONG64 FileId, ULONG64 Offset, PVOID OutBuf, ULONG Len)
{
    ULONG idx, probe, stripe, stripeLen;
    LARGE_INTEGER foff;
    IO_STATUS_BLOCK iosb;
    NTSTATUS st;
    BOOLEAN hit = FALSE;

    if (!g_RbFlt.L2Enabled || !g_FltL2.Ready || !OutBuf ||
        Len != RB_FLT_L2_BLOCK_SIZE || (Offset & (RB_FLT_L2_BLOCK_SIZE - 1u)) != 0 ||
        KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return FALSE;
    }

    idx = RbFltL2Hash(VolumeId, FileId, Offset) % g_FltL2.SlotCount;
    stripe = RbFltL2StripeOf(idx);
    stripeLen = g_FltL2.SlotCount / RB_FLT_L2_STRIPES;
    if (stripeLen == 0) {
        stripeLen = g_FltL2.SlotCount;
    }

    ExAcquireFastMutex(&g_FltL2.StripeLocks[stripe]);
    if (!g_FltL2.Ready || !g_FltL2.Index || !g_FltL2.FileHandle) {
        ExReleaseFastMutex(&g_FltL2.StripeLocks[stripe]);
        return FALSE;
    }
    {
        ULONG base = stripe * stripeLen;
        ULONG local = idx % stripeLen;
        for (probe = 0; probe < 16 && probe < stripeLen; probe++) {
            ULONG slot = base + ((local + probe) % stripeLen);
            RB_FLT_L2_ENTRY *e = &g_FltL2.Index[slot];
            if (e->Valid && e->VolumeId == VolumeId && e->FileId == FileId && e->Offset == Offset) {
                foff.QuadPart = (LONGLONG)slot * (LONGLONG)RB_FLT_L2_BLOCK_SIZE;
                st = ZwReadFile(g_FltL2.FileHandle, NULL, NULL, NULL, &iosb,
                                OutBuf, Len, &foff, NULL);
                if (NT_SUCCESS(st) && iosb.Information == Len &&
                    RbFltCrc32((const UCHAR *)OutBuf, Len) == e->DataCrc32) {
                    g_RbFlt.CpuSlots[RbFltCpuIdx()].L2Hits++;
                    hit = TRUE;
                } else {
                    e->Valid = 0;
                }
                break;
            }
        }
    }
    ExReleaseFastMutex(&g_FltL2.StripeLocks[stripe]);
    return hit;
}

VOID RbFltL2Promote(ULONG64 VolumeId, ULONG64 FileId, ULONG64 Offset, const VOID *Data, ULONG Len)
{
    ULONG idx, slot, stripe, stripeLen;
    LARGE_INTEGER foff;
    IO_STATUS_BLOCK iosb;
    NTSTATUS st;

    if (!g_RbFlt.L2Enabled || !g_FltL2.Ready || !Data ||
        Len != RB_FLT_L2_BLOCK_SIZE || (Offset & (RB_FLT_L2_BLOCK_SIZE - 1u)) != 0 ||
        KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return;
    }

    idx = RbFltL2Hash(VolumeId, FileId, Offset) % g_FltL2.SlotCount;
    stripe = RbFltL2StripeOf(idx);
    stripeLen = g_FltL2.SlotCount / RB_FLT_L2_STRIPES;
    if (stripeLen == 0) {
        stripeLen = g_FltL2.SlotCount;
    }
    slot = (stripe * stripeLen) + (idx % stripeLen);

    ExAcquireFastMutex(&g_FltL2.StripeLocks[stripe]);
    if (g_FltL2.Ready && g_FltL2.Index && g_FltL2.FileHandle) {
        foff.QuadPart = (LONGLONG)slot * (LONGLONG)RB_FLT_L2_BLOCK_SIZE;
        st = ZwWriteFile(g_FltL2.FileHandle, NULL, NULL, NULL, &iosb,
                         (PVOID)Data, Len, &foff, NULL);
        if (NT_SUCCESS(st) && iosb.Information == Len) {
            g_FltL2.Index[slot].VolumeId  = VolumeId;
            g_FltL2.Index[slot].FileId    = FileId;
            g_FltL2.Index[slot].Offset    = Offset;
            g_FltL2.Index[slot].DataCrc32 = RbFltCrc32((const UCHAR *)Data, Len);
            g_FltL2.Index[slot].Valid     = 1;
            InterlockedIncrement64(&g_RbFlt.L2Promotes);
        }
    }
    ExReleaseFastMutex(&g_FltL2.StripeLocks[stripe]);
}

VOID RbFltL2DropFile(ULONG64 VolumeId, ULONG64 FileId)
{
    ULONG s, i, stripeLen;
    if (!g_FltL2.Index) {
        return;
    }
    stripeLen = g_FltL2.SlotCount / RB_FLT_L2_STRIPES;
    if (stripeLen == 0) {
        stripeLen = g_FltL2.SlotCount;
    }
    for (s = 0; s < RB_FLT_L2_STRIPES; s++) {
        ULONG base = s * stripeLen;
        ULONG end = (s == RB_FLT_L2_STRIPES - 1) ? g_FltL2.SlotCount : (base + stripeLen);
        ExAcquireFastMutex(&g_FltL2.StripeLocks[s]);
        if (g_FltL2.Index) {
            for (i = base; i < end; i++) {
                if (g_FltL2.Index[i].Valid &&
                    g_FltL2.Index[i].VolumeId == VolumeId &&
                    g_FltL2.Index[i].FileId == FileId) {
                    g_FltL2.Index[i].Valid = 0;
                }
            }
        }
        ExReleaseFastMutex(&g_FltL2.StripeLocks[s]);
    }
}

/*
 * RAMBlockCache V12 FltMgr Minifilter — L2 持久缓存（按 VolumeId + FileId + Offset 索引）
 */
#include "rb_flt_common.h"

typedef struct _RB_FLT_L2_ENTRY {
    ULONG64 VolumeId;
    ULONG64 FileId;
    ULONG64 Offset;
    ULONG   DataCrc32;
    ULONG   Valid;
} RB_FLT_L2_ENTRY;

typedef struct _RB_FLT_L2_STATE {
    FAST_MUTEX       Lock;
    HANDLE           FileHandle;
    PFILE_OBJECT     FileObject;
    RB_FLT_L2_ENTRY *Index;
    ULONG            SlotCount;
    ULONG            NextEvict;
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

NTSTATUS RbFltL2Init(PCWSTR ContainerPath, ULONG64 MaxBytes)
{
    UNICODE_STRING path;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK iosb;
    LARGE_INTEGER allocSz;
    NTSTATUS st;

    ExInitializeFastMutex(&g_FltL2.Lock);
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
    allocSz.QuadPart = (LONGLONG)g_FltL2.SlotCount * (LONGLONG)RB_FLT_L2_BLOCK_SIZE;

    st = ZwCreateFile(&g_FltL2.FileHandle,
                      GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE,
                      &oa,
                      &iosb,
                      &allocSz,
                      FILE_ATTRIBUTE_NORMAL,
                      0,
                      FILE_OPEN_IF,
                      FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT | FILE_NO_INTERMEDIATE_BUFFERING,
                      NULL,
                      0);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(g_FltL2.Index, RB_FLT_POOL_TAG);
        g_FltL2.Index = NULL;
        return st;
    }
    g_FltL2.Ready = TRUE;
    return STATUS_SUCCESS;
}

VOID RbFltL2Shutdown(VOID)
{
    ExAcquireFastMutex(&g_FltL2.Lock);
    g_FltL2.Ready = FALSE;
    if (g_FltL2.FileHandle) {
        ZwClose(g_FltL2.FileHandle);
        g_FltL2.FileHandle = NULL;
    }
    if (g_FltL2.Index) {
        ExFreePoolWithTag(g_FltL2.Index, RB_FLT_POOL_TAG);
        g_FltL2.Index = NULL;
    }
    ExReleaseFastMutex(&g_FltL2.Lock);
}

BOOLEAN RbFltL2Lookup(ULONG64 VolumeId, ULONG64 FileId, ULONG64 Offset, PVOID OutBuf, ULONG Len)
{
    ULONG idx, probe;
    LARGE_INTEGER foff;
    IO_STATUS_BLOCK iosb;
    NTSTATUS st;
    BOOLEAN hit = FALSE;

    if (!g_RbFlt.L2Enabled || !g_FltL2.Ready || !OutBuf ||
        Len != RB_FLT_L2_BLOCK_SIZE || (Offset & (RB_FLT_L2_BLOCK_SIZE - 1u)) != 0 ||
        KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return FALSE;
    }

    ExAcquireFastMutex(&g_FltL2.Lock);
    if (!g_FltL2.Ready || !g_FltL2.Index) {
        ExReleaseFastMutex(&g_FltL2.Lock);
        return FALSE;
    }
    idx = RbFltL2Hash(VolumeId, FileId, Offset);
    for (probe = 0; probe < 8; probe++) {
        ULONG slot = (idx + probe) % g_FltL2.SlotCount;
        RB_FLT_L2_ENTRY *e = &g_FltL2.Index[slot];
        if (e->Valid && e->VolumeId == VolumeId && e->FileId == FileId && e->Offset == Offset) {
            foff.QuadPart = (LONGLONG)slot * (LONGLONG)RB_FLT_L2_BLOCK_SIZE;
            st = ZwReadFile(g_FltL2.FileHandle, NULL, NULL, NULL, &iosb,
                            OutBuf, Len, &foff, NULL);
            if (NT_SUCCESS(st) && iosb.Information == Len &&
                RbFltCrc32((const UCHAR *)OutBuf, Len) == e->DataCrc32) {
                InterlockedIncrement64(&g_RbFlt.L2Hits);
                hit = TRUE;
            } else {
                e->Valid = 0;
            }
            break;
        }
    }
    ExReleaseFastMutex(&g_FltL2.Lock);
    return hit;
}

VOID RbFltL2Promote(ULONG64 VolumeId, ULONG64 FileId, ULONG64 Offset, const VOID *Data, ULONG Len)
{
    ULONG idx, slot;
    LARGE_INTEGER foff;
    IO_STATUS_BLOCK iosb;
    NTSTATUS st;

    if (!g_RbFlt.L2Enabled || !g_FltL2.Ready || !Data ||
        Len != RB_FLT_L2_BLOCK_SIZE || (Offset & (RB_FLT_L2_BLOCK_SIZE - 1u)) != 0 ||
        KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return;
    }

    ExAcquireFastMutex(&g_FltL2.Lock);
    if (g_FltL2.Ready && g_FltL2.Index && g_FltL2.FileHandle) {
        idx = RbFltL2Hash(VolumeId, FileId, Offset);
        slot = idx % g_FltL2.SlotCount;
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
    ExReleaseFastMutex(&g_FltL2.Lock);
}

VOID RbFltL2DropFile(ULONG64 VolumeId, ULONG64 FileId)
{
    ULONG i;
    if (!g_FltL2.Index) {
        return;
    }
    ExAcquireFastMutex(&g_FltL2.Lock);
    if (g_FltL2.Index) {
        for (i = 0; i < g_FltL2.SlotCount; i++) {
            if (g_FltL2.Index[i].Valid &&
                g_FltL2.Index[i].VolumeId == VolumeId &&
                g_FltL2.Index[i].FileId == FileId) {
                g_FltL2.Index[i].Valid = 0;
            }
        }
    }
    ExReleaseFastMutex(&g_FltL2.Lock);
}

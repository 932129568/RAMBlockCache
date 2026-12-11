/*
 * Experimental disk-backed L2 slots. Keep this backend unavailable until file
 * identity, invalidation ordering, and same-stack I/O have been verified.
 * The index is volatile: cached bytes alone cannot prove source freshness.
 */
#include "rb_flt_common.h"

static const BOOLEAN g_FltDiskL2Available = FALSE;

typedef struct _RB_FLT_L2_ENTRY {
    ULONG64 VolumeId;
    ULONG64 FileId;
    ULONG64 Offset;
    ULONG   DataCrc32;
    ULONG   Valid;
} RB_FLT_L2_ENTRY;

typedef struct _RB_FLT_L2_STATE {
    EX_PUSH_LOCK     StripeLocks[RB_FLT_L2_STRIPES];
    HANDLE           FileHandle;
    RB_FLT_L2_ENTRY *Index;
    ULONG            SlotsPerStripe;
    volatile LONG    Ready;
} RB_FLT_L2_STATE;

static RB_FLT_L2_STATE g_FltL2;

static VOID RbFltL2LockStripe(ULONG stripe)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&g_FltL2.StripeLocks[stripe]);
}

static VOID RbFltL2UnlockStripe(ULONG stripe)
{
    ExReleasePushLockExclusive(&g_FltL2.StripeLocks[stripe]);
    KeLeaveCriticalRegion();
}

static BOOLEAN RbFltL2IsReady(VOID)
{
    return InterlockedCompareExchange(&g_FltL2.Ready, 0, 0) != 0;
}

static BOOLEAN RbFltL2CanIssueIo(VOID)
{
    return KeGetCurrentIrql() == PASSIVE_LEVEL &&
           !KeAreAllApcsDisabled() &&
           PsGetCurrentProcess() == PsInitialSystemProcess;
}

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

static ULONG RbFltL2Slot(ULONG64 vid, ULONG64 fid, ULONG64 off)
{
    ULONG64 hash = vid ^ (fid * 0x9E3779B97F4A7C15ULL) ^ (off / RB_FLT_L2_BLOCK_SIZE);
    hash ^= hash >> 33;
    hash *= 0xFF51AFD7ED558CCDULL;
    return (ULONG)(hash % (g_FltL2.SlotsPerStripe * RB_FLT_L2_STRIPES));
}

NTSTATUS RbFltL2Init(PCWSTR ContainerPath, ULONG64 MaxBytes)
{
    UNICODE_STRING path;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK iosb;
    LARGE_INTEGER allocSz;
    ULONG64 slots;
    NTSTATUS st;

    if (!ContainerPath) {
        return STATUS_SUCCESS;
    }
    if (!g_FltDiskL2Available) {
        return STATUS_NOT_SUPPORTED;
    }
    if (!RbFltL2CanIssueIo()) {
        return STATUS_INVALID_DEVICE_STATE;
    }

    slots = MaxBytes / RB_FLT_L2_BLOCK_SIZE;
    if (slots > RB_FLT_L2_INDEX_SLOTS) {
        slots = RB_FLT_L2_INDEX_SLOTS;
    }
    slots -= slots % RB_FLT_L2_STRIPES;
    if (slots == 0) {
        return STATUS_INVALID_PARAMETER;
    }

    /* DriverEntry is the sole initializer, before the filter starts. Zeroed
     * push locks are valid. Allocate a fresh index for every filter load. */
    g_FltL2.SlotsPerStripe = (ULONG)(slots / RB_FLT_L2_STRIPES);
    g_FltL2.Index = (RB_FLT_L2_ENTRY *)ExAllocatePool2(
        POOL_FLAG_NON_PAGED, sizeof(RB_FLT_L2_ENTRY) * (SIZE_T)slots, RB_FLT_POOL_TAG);
    if (!g_FltL2.Index) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlInitUnicodeString(&path, ContainerPath);
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    allocSz.QuadPart = (LONGLONG)(slots * RB_FLT_L2_BLOCK_SIZE);
    st = ZwCreateFile(&g_FltL2.FileHandle,
                      GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &oa, &iosb,
                      &allocSz, FILE_ATTRIBUTE_NORMAL, 0, FILE_OPEN_IF,
                      FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
                      NULL, 0);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(g_FltL2.Index, RB_FLT_POOL_TAG);
        g_FltL2.Index = NULL;
        return st;
    }

    InterlockedExchange(&g_FltL2.Ready, 1);
    return STATUS_SUCCESS;
}

VOID RbFltL2Shutdown(VOID)
{
    HANDLE fileHandle;
    RB_FLT_L2_ENTRY *index;
    ULONG i;

    InterlockedExchange(&g_FltL2.Ready, 0);
    if (g_FltL2.SlotsPerStripe == 0) {
        return;
    }

    /* DriverEntry failure and filter unload both invoke this at PASSIVE_LEVEL.
     * Detach storage only after all in-flight stripe operations have left. */
    for (i = 0; i < RB_FLT_L2_STRIPES; ++i) {
        RbFltL2LockStripe(i);
    }
    fileHandle = g_FltL2.FileHandle;
    g_FltL2.FileHandle = NULL;
    index = g_FltL2.Index;
    g_FltL2.Index = NULL;
    for (i = RB_FLT_L2_STRIPES; i > 0; --i) {
        RbFltL2UnlockStripe(i - 1);
    }

    if (fileHandle) {
        ZwClose(fileHandle);
    }
    if (index) {
        ExFreePoolWithTag(index, RB_FLT_POOL_TAG);
    }
}

BOOLEAN RbFltL2Lookup(ULONG64 VolumeId, ULONG64 FileId, ULONG64 Offset, PVOID OutBuf, ULONG Len)
{
    ULONG slot, stripe;
    LARGE_INTEGER fileOffset;
    IO_STATUS_BLOCK iosb;
    RB_FLT_L2_ENTRY *entry;
    PVOID buffer;
    NTSTATUS st;
    BOOLEAN hit = FALSE;

    if (!g_RbFlt.L2Enabled || !RbFltL2IsReady() || !OutBuf ||
        Len != RB_FLT_L2_BLOCK_SIZE || (Offset & (RB_FLT_L2_BLOCK_SIZE - 1u)) != 0 ||
        !RbFltL2CanIssueIo()) {
        return FALSE;
    }

    buffer = ExAllocatePool2(POOL_FLAG_NON_PAGED, Len, RB_FLT_POOL_TAG);
    if (!buffer) {
        return FALSE;
    }

    slot = RbFltL2Slot(VolumeId, FileId, Offset);
    stripe = slot / g_FltL2.SlotsPerStripe;
    RbFltL2LockStripe(stripe);
    if (RbFltL2IsReady()) {
        entry = &g_FltL2.Index[slot];
        if (entry->Valid && entry->VolumeId == VolumeId && entry->FileId == FileId &&
            entry->Offset == Offset) {
            fileOffset.QuadPart = (LONGLONG)slot * RB_FLT_L2_BLOCK_SIZE;
            st = ZwReadFile(g_FltL2.FileHandle, NULL, NULL, NULL, &iosb,
                            buffer, Len, &fileOffset, NULL);
            if (st == STATUS_SUCCESS && iosb.Information == Len &&
                RbFltCrc32((const UCHAR *)buffer, Len) == entry->DataCrc32 &&
                RbFltL2IsReady()) {
                RtlCopyMemory(OutBuf, buffer, Len);
                g_RbFlt.CpuSlots[RbFltCpuIdx()].L2Hits++;
                hit = TRUE;
            } else {
                entry->Valid = 0;
            }
        }
    }
    RbFltL2UnlockStripe(stripe);
    ExFreePoolWithTag(buffer, RB_FLT_POOL_TAG);
    return hit;
}

VOID RbFltL2Promote(ULONG64 VolumeId, ULONG64 FileId, ULONG64 Offset, const VOID *Data, ULONG Len)
{
    ULONG slot, stripe;
    LARGE_INTEGER fileOffset;
    IO_STATUS_BLOCK iosb;
    RB_FLT_L2_ENTRY *entry;
    NTSTATUS st;

    if (!g_RbFlt.L2Enabled || !RbFltL2IsReady() || !Data ||
        Len != RB_FLT_L2_BLOCK_SIZE || (Offset & (RB_FLT_L2_BLOCK_SIZE - 1u)) != 0 ||
        !RbFltL2CanIssueIo()) {
        return;
    }

    slot = RbFltL2Slot(VolumeId, FileId, Offset);
    stripe = slot / g_FltL2.SlotsPerStripe;
    RbFltL2LockStripe(stripe);
    if (RbFltL2IsReady()) {
        entry = &g_FltL2.Index[slot];
        entry->Valid = 0;
        fileOffset.QuadPart = (LONGLONG)slot * RB_FLT_L2_BLOCK_SIZE;
        st = ZwWriteFile(g_FltL2.FileHandle, NULL, NULL, NULL, &iosb,
                         (PVOID)Data, Len, &fileOffset, NULL);
        if (st == STATUS_SUCCESS && iosb.Information == Len && RbFltL2IsReady()) {
            entry->VolumeId = VolumeId;
            entry->FileId = FileId;
            entry->Offset = Offset;
            entry->DataCrc32 = RbFltCrc32((const UCHAR *)Data, Len);
            entry->Valid = 1;
            InterlockedIncrement64(&g_RbFlt.L2Promotes);
        }
    }
    RbFltL2UnlockStripe(stripe);
}

VOID RbFltL2DropFile(ULONG64 VolumeId, ULONG64 FileId)
{
    ULONG stripe, slot, end;

    if (!RbFltL2IsReady()) {
        return;
    }
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || KeAreAllApcsDisabled()) {
        /* A mutation that cannot wait invalidates this entire L2 session. */
        InterlockedExchange(&g_FltL2.Ready, 0);
        return;
    }

    for (stripe = 0; stripe < RB_FLT_L2_STRIPES; ++stripe) {
        slot = stripe * g_FltL2.SlotsPerStripe;
        end = slot + g_FltL2.SlotsPerStripe;
        RbFltL2LockStripe(stripe);
        if (RbFltL2IsReady()) {
            for (; slot < end; ++slot) {
                RB_FLT_L2_ENTRY *entry = &g_FltL2.Index[slot];
                if (entry->Valid && entry->VolumeId == VolumeId && entry->FileId == FileId) {
                    entry->Valid = 0;
                }
            }
        }
        RbFltL2UnlockStripe(stripe);
    }
}

/*
 * RAMBlockCache V12 FltMgr Minifilter read-only admission and revocation.
 */
#include "rb_flt_common.h"

/* The WDK hides these wire definitions when targeting older Windows versions. */
#define RB_FLT_FSCTL_MANAGE_BYPASS_IO \
    CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 274, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define RB_FLT_BYPASS_IO_QUERY 3u
#define RB_FLT_BYPASS_IO_GET_INFO 8u

typedef struct _RB_FLT_BYPASS_IO_INPUT {
    ULONG   Operation;
    ULONG   Flags;
    ULONG64 Reserved1;
    ULONG64 Reserved2;
} RB_FLT_BYPASS_IO_INPUT;
C_ASSERT(sizeof(RB_FLT_BYPASS_IO_INPUT) == 24);

static BOOLEAN RbFltHasSubstrCI(const UNICODE_STRING *hay, PCWSTR needle)
{
    UNICODE_STRING nd;
    ULONG i, nChars;
    if (!hay || !hay->Buffer || !needle) return FALSE;
    RtlInitUnicodeString(&nd, needle);
    if (nd.Length == 0 || hay->Length < nd.Length) return FALSE;
    nChars = (hay->Length - nd.Length) / sizeof(WCHAR);
    for (i = 0; i <= nChars; i++) {
        UNICODE_STRING slice;
        slice.Buffer        = hay->Buffer + i;
        slice.Length        = nd.Length;
        slice.MaximumLength = nd.Length;
        if (RtlEqualUnicodeString(&slice, &nd, TRUE)) {
            return TRUE;
        }
    }
    return FALSE;
}

static BOOLEAN RbFltCheckDataNameBypass(PFLT_CALLBACK_DATA Data)
{
    PFLT_FILE_NAME_INFORMATION ni = NULL;
    BOOLEAN bypass = FALSE;
    if (!NT_SUCCESS(FltGetFileNameInformation(
            Data,
            FLT_FILE_NAME_NORMALIZED | FLT_FILE_NAME_QUERY_DEFAULT,
            &ni)) || !ni) {
        return TRUE;
    }
    if (RbFltHasSubstrCI(&ni->Name, L"\\System Volume Information\\") ||
        RbFltHasSubstrCI(&ni->Name, L"\\$Recycle.Bin\\") ||
        RbFltHasSubstrCI(&ni->Name, L"\\$Extend\\") ||
        RbFltHasSubstrCI(&ni->Name, L".tmp") ||
        RbFltHasSubstrCI(&ni->Name, L"pagefile.sys") ||
        RbFltHasSubstrCI(&ni->Name, L"hiberfil.sys") ||
        (g_RbFlt.ExcludePrefix[0] != L'\0' && RbFltHasSubstrCI(&ni->Name, g_RbFlt.ExcludePrefix))) {
        bypass = TRUE;
    }
    FltReleaseFileNameInformation(ni);
    return bypass;
}

VOID NTAPI RbFltInstanceCtxCleanup(PFLT_CONTEXT Context, FLT_CONTEXT_TYPE ContextType)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(ContextType);
}

static VOID RbFltReleaseBackingFile(PRB_FLT_STREAM_CTX sctx)
{
    PFILE_OBJECT fileObject = InterlockedExchangePointer(
        (PVOID volatile *)&sctx->BackingFileObj, NULL);
    if (fileObject) {
        ObDereferenceObject(fileObject);
    }
}

VOID NTAPI RbFltStreamCtxCleanup(PFLT_CONTEXT Context, FLT_CONTEXT_TYPE ContextType)
{
    PRB_FLT_STREAM_CTX sctx = (PRB_FLT_STREAM_CTX)Context;
    UNREFERENCED_PARAMETER(ContextType);

    if (sctx->Stream) {
        rb_stream_destroy(sctx->Stream);
    }
    RbFltReleaseBackingFile(sctx);
    InterlockedDecrement(&g_RbFlt.ReadStreams);
}

static VOID RbFltSetBypass(PRB_FLT_STREAM_CTX sctx, RB_FLT_STREAM_STATE state)
{
    /* [FIX 2026-12-11] Once revoked, this context never admits hits again.
     * Revocation can run under file-system locks and must not issue I/O. */
    if (InterlockedCompareExchange(&sctx->State, state, RB_FLT_STREAM_ACTIVE_CACHED) ==
            RB_FLT_STREAM_ACTIVE_CACHED && sctx->Stream) {
        rb_stream_view_gen_bump(sctx->Stream);
    }
}

VOID RbFltRevokeStreamCache(PCFLT_RELATED_OBJECTS FltObjects, RB_FLT_STREAM_STATE state)
{
    PRB_FLT_STREAM_CTX sctx = NULL;

    if (KeGetCurrentIrql() <= APC_LEVEL && FltObjects->FileObject &&
        NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                                       (PFLT_CONTEXT *)&sctx))) {
        RbFltSetBypass(sctx, state);
        FltReleaseContext(sctx);
    }
}

#ifdef RB_V13_LAB
/* Only the manual, telemetry-enabled read-only experiment may accept an
 * existing data section. Never query the disk in a read callback. Require
 * independent disk and filesystem checks on every candidate open. */
static BOOLEAN RbFltVerifyReadOnlyVolume(PCFLT_RELATED_OBJECTS objects)
{
    BOOLEAN writable = TRUE;
    ULONG returned = 0;
    union {
        FILE_FS_ATTRIBUTE_INFORMATION info;
        UCHAR buffer[512];
    } attributes;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL ||
        FltIsVolumeWritable(objects->Volume, &writable) != STATUS_SUCCESS || writable) {
        RbFltCountAdmission(RbFltDiagReadOnlyDiskRejected);
        return FALSE;
    }
    if (FltQueryVolumeInformationFile(objects->Instance, objects->FileObject,
            &attributes, sizeof(attributes), FileFsAttributeInformation, &returned) != STATUS_SUCCESS ||
        returned < FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName) ||
        !FlagOn(attributes.info.FileSystemAttributes, FILE_READ_ONLY_VOLUME)) {
        RbFltCountAdmission(RbFltDiagReadOnlyFsRejected);
        return FALSE;
    }
    RbFltCountAdmission(RbFltDiagReadOnlyVerified);
    return TRUE;
}

static BOOLEAN RbFltLabDataAllowed(PSECTION_OBJECT_POINTERS sections)
{
    /* An extra veto, never a substitute for both read-only checks. */
    return g_RbFlt.ReadOnlyVolumeLab && KeGetCurrentIrql() <= APC_LEVEL &&
           MmDoesFileHaveUserWritableReferences(sections) == 0;
}

BOOLEAN RbFltVerifyOwnerSections(PRB_FLT_STREAM_CTX sctx, PFILE_OBJECT fileObject)
{
    PSECTION_OBJECT_POINTERS sections = fileObject->SectionObjectPointer;
    if (!sections || sections->ImageSectionObject ||
        (sections->DataSectionObject && !RbFltLabDataAllowed(sections))) {
        RbFltSetBypass(sctx, RB_FLT_STREAM_BYPASS_MMAP);
        RbFltCountAdmission(RbFltDiagSectionRevoked);
        return FALSE;
    }
    return ReadAcquire(&sctx->State) == RB_FLT_STREAM_ACTIVE_CACHED;
}
#endif

static VOID RbFltAdmitReadOnlyOpen(PCFLT_RELATED_OBJECTS FltObjects)
{
    PFILE_OBJECT fileObject = FltObjects->FileObject;
    PRB_FLT_STREAM_CTX sctx = NULL;
    FILE_BASIC_INFORMATION basic;
    FILE_STANDARD_INFORMATION standard;
    FLT_VOLUME_PROPERTIES properties;
    ULONG propertiesLength;
    NTSTATUS status;

    if (!g_RbFlt.Engine) {
        RbFltCountAdmission(RbFltDiagOpenMetadata);
        return;
    }
    if (!NT_SUCCESS(FltQueryInformationFile(FltObjects->Instance, fileObject,
            &basic, sizeof(basic), FileBasicInformation, NULL))) {
        RbFltCountAdmission(RbFltDiagOpenBasic);
        return;
    }
    if (FlagOn(basic.FileAttributes, FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ENCRYPTED |
               FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SPARSE_FILE |
               FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_OFFLINE)) {
        RbFltCountAdmission(RbFltDiagOpenAttributes);
        return;
    }
    if (!NT_SUCCESS(FltQueryInformationFile(FltObjects->Instance, fileObject,
            &standard, sizeof(standard), FileStandardInformation, NULL))) {
        RbFltCountAdmission(RbFltDiagOpenStandard);
        return;
    }
    if (standard.Directory || standard.DeletePending || standard.EndOfFile.QuadPart <= 0) {
        RbFltCountAdmission(RbFltDiagOpenFileState);
        return;
    }
    /* The fixed volume properties contain the device buffer alignment and sector size.
     * BUFFER_OVERFLOW means only the optional names did not fit. */
    status = FltGetVolumeProperties(FltObjects->Volume, &properties, sizeof(properties),
                                    &propertiesLength);
    if (!NT_SUCCESS(status) && status != STATUS_BUFFER_OVERFLOW) {
        RbFltCountAdmission(RbFltDiagOpenAlignment);
        return;
    }
    if (!properties.SectorSize) {
        RbFltCountAdmission(RbFltDiagOpenVolume);
        return;
    }

    /* The core allocates per-stream index and lock tables outside its data budget. */
    if (InterlockedIncrement(&g_RbFlt.ReadStreams) > RB_FLT_STREAM_LIMIT) {
        InterlockedDecrement(&g_RbFlt.ReadStreams);
        RbFltCountAdmission(RbFltDiagOpenCapacity);
        return;
    }
    status = FltAllocateContext(g_RbFlt.Filter, FLT_STREAM_CONTEXT,
                                sizeof(RB_FLT_STREAM_CTX), NonPagedPoolNx,
                                (PFLT_CONTEXT *)&sctx);
    if (!NT_SUCCESS(status)) {
        InterlockedDecrement(&g_RbFlt.ReadStreams);
        RbFltCountAdmission(RbFltDiagOpenAllocation);
        return;
    }

    RtlZeroMemory(sctx, sizeof(*sctx));
    sctx->Instance      = FltObjects->Instance;
    sctx->KnownFileSize = standard.EndOfFile.QuadPart;
    sctx->SectorSize    = properties.SectorSize;
    sctx->AlignmentMask = properties.AlignmentRequirement;
    sctx->State         = RB_FLT_STREAM_ACTIVE_CACHED;
    sctx->Stream        = rb_stream_create(g_RbFlt.Engine, (rb_u64)(ULONG_PTR)sctx);
    if (sctx->Stream) {
        ObReferenceObject(fileObject);
        sctx->BackingFileObj = fileObject;
        status = FltSetStreamContext(FltObjects->Instance, fileObject,
                                     FLT_SET_CONTEXT_KEEP_IF_EXISTS, sctx, NULL);
#ifdef RB_V13_LAB
        /* Publish before rechecking to close the gap before section callbacks
         * can find us. A revoked stream cannot become active on this handle. */
        if (NT_SUCCESS(status) && !RbFltVerifyOwnerSections(sctx, fileObject)) {
            FltReleaseContext(sctx);
            return;
        }
#endif
        RbFltCountAdmission(NT_SUCCESS(status) ? RbFltDiagOpenAdmitted : RbFltDiagOpenContext);
    } else {
        RbFltCountAdmission(RbFltDiagOpenAllocation);
    }
    FltReleaseContext(sctx);
}

static BOOLEAN RbFltRejectSectionState(PSECTION_OBJECT_POINTERS sections)
{
    const BOOLEAN dataSection = sections && sections->DataSectionObject != NULL;
    const BOOLEAN imageSection = sections && sections->ImageSectionObject != NULL;
    if (sections && !dataSection && !imageSection) {
        return FALSE;
    }
#ifdef RB_V13_LAB
    if (sections && dataSection && !imageSection && RbFltLabDataAllowed(sections)) {
        RbFltCountAdmission(RbFltDiagReadOnlyData);
        return FALSE;
    }
#endif

    /* [FIX 2026-12-13] Keep the aggregate counter for older readers. Data
     * and image are independent observations and can both be present. */
    RbFltCountAdmission(RbFltDiagOpenSections);
    if (!sections) {
        RbFltCountAdmission(RbFltDiagOpenSectionPointersMissing);
    }
    if (dataSection) {
        RbFltCountAdmission(RbFltDiagOpenDataSection);
    }
    if (imageSection) {
        RbFltCountAdmission(RbFltDiagOpenImageSection);
    }
    return TRUE;
}

FLT_POSTOP_CALLBACK_STATUS FLTAPI RbFltPostCreate(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects,
    PVOID CompletionContext, FLT_POST_OPERATION_FLAGS Flags)
{
    PFILE_OBJECT fileObject = FltObjects->FileObject;
    PSECTION_OBJECT_POINTERS sections;
    FLT_FILESYSTEM_TYPE fileSystem;
    ULONG disposition;
    ULONG options;
    UNREFERENCED_PARAMETER(CompletionContext);

    if (FlagOn(Flags, FLTFL_POST_OPERATION_DRAINING) ||
        !NT_SUCCESS(Data->IoStatus.Status) ||
        Data->IoStatus.Status == STATUS_REPARSE || !fileObject) {
        return FLT_POSTOP_FINISHED_PROCESSING;
    }

    disposition = Data->Iopb->Parameters.Create.Options >> 24;
    options = Data->Iopb->Parameters.Create.Options & 0x00FFFFFFu;
    if (fileObject->WriteAccess || fileObject->DeleteAccess ||
        disposition == FILE_SUPERSEDE || disposition == FILE_OVERWRITE ||
        disposition == FILE_OVERWRITE_IF || FlagOn(options, FILE_DELETE_ON_CLOSE)) {
        RbFltRevokeStreamCache(FltObjects, RB_FLT_STREAM_BYPASS_CONCURRENT);
        return FLT_POSTOP_FINISHED_PROCESSING;
    }

    /* [FIX 2026-12-11] This experiment serves aligned, explicit-offset reads
     * on the exact exclusive, read-only NTFS file object that was admitted. */
    sections = fileObject->SectionObjectPointer;
    if (!g_RbFlt.ReadEnabledDefault ||
        InterlockedCompareExchange(&g_RbFlt.Unloading, 0, 0) != 0 ||
        Data->RequestorMode != UserMode || !fileObject->ReadAccess ||
        disposition != FILE_OPEN || Data->Iopb->Parameters.Create.ShareAccess != 0 ||
        !FlagOn(fileObject->Flags, FO_NO_INTERMEDIATE_BUFFERING) ||
        FlagOn(fileObject->Flags, FO_SYNCHRONOUS_IO | FO_VOLUME_OPEN) ||
        FlagOn(options, FILE_DIRECTORY_FILE | FILE_OPEN_FOR_BACKUP_INTENT |
               FILE_OPEN_REPARSE_POINT | FILE_OPEN_BY_FILE_ID)) {
        RbFltCountAdmission(RbFltDiagOpenOptions);
        return FLT_POSTOP_FINISHED_PROCESSING;
    }
#ifndef RB_V13_LAB
    if (RbFltRejectSectionState(sections)) {
        return FLT_POSTOP_FINISHED_PROCESSING;
    }
#endif
    if (IoIsFileOriginRemote(fileObject) ||
        !NT_SUCCESS(FltGetFileSystemType(FltObjects->Instance, &fileSystem)) ||
        fileSystem != FLT_FSTYPE_NTFS) {
        RbFltCountAdmission(RbFltDiagOpenFilesystem);
#ifdef RB_V13_LAB
    } else if (g_RbFlt.ReadOnlyVolumeLab && !RbFltVerifyReadOnlyVolume(FltObjects)) {
        return FLT_POSTOP_FINISHED_PROCESSING;
    } else if (RbFltRejectSectionState(sections)) {
        return FLT_POSTOP_FINISHED_PROCESSING;
#endif
    } else if (RbFltCheckDataNameBypass(Data)) {
        RbFltCountAdmission(RbFltDiagOpenName);
    } else {
        RbFltAdmitReadOnlyOpen(FltObjects);
    }

    return FLT_POSTOP_FINISHED_PROCESSING;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreAcquireSectionSync(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    UNREFERENCED_PARAMETER(CompletionContext);
    if (Data->Iopb->Parameters.AcquireForSectionSynchronization.SyncType == SyncTypeCreateSection) {
        RbFltRevokeStreamCache(FltObjects, RB_FLT_STREAM_BYPASS_MMAP);
    }
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreFsctl(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    UNREFERENCED_PARAMETER(CompletionContext);
    if (FLT_IS_IRP_OPERATION(Data) &&
        (Data->Iopb->MinorFunction == IRP_MN_USER_FS_REQUEST ||
         Data->Iopb->MinorFunction == IRP_MN_KERNEL_CALL)) {
        switch (Data->Iopb->Parameters.FileSystemControl.Common.FsControlCode) {
        case FSCTL_GET_COMPRESSION:
        case FSCTL_QUERY_ALLOCATED_RANGES:
            /* [FIX 2026-12-13] These requests only report stream metadata. */
            return FLT_PREOP_SUCCESS_NO_CALLBACK;
        case RB_FLT_FSCTL_MANAGE_BYPASS_IO: {
            const RB_FLT_BYPASS_IO_INPUT *request =
                Data->Iopb->Parameters.FileSystemControl.Buffered.SystemBuffer;
            if (Data->Iopb->Parameters.FileSystemControl.Buffered.InputBufferLength >=
                    sizeof(RB_FLT_BYPASS_IO_INPUT) && request &&
                (request->Operation == RB_FLT_BYPASS_IO_QUERY ||
                 request->Operation == RB_FLT_BYPASS_IO_GET_INFO)) {
                return FLT_PREOP_SUCCESS_NO_CALLBACK;
            }
            break;
        }
        default:
            break;
        }
    }

    /* Revoke before forwarding ENABLE, since later reads can skip this filter.
     * The same context remains bypassed even if Windows later disables BypassIO. */
    RbFltRevokeStreamCache(FltObjects, RB_FLT_STREAM_BYPASS_CONCURRENT);
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreSetInfo(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(CompletionContext);
    RbFltRevokeStreamCache(FltObjects, RB_FLT_STREAM_BYPASS_CONCURRENT);
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreLockControl(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(CompletionContext);
    RbFltRevokeStreamCache(FltObjects, RB_FLT_STREAM_BYPASS_CONCURRENT);
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreCleanup(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    PFILE_OBJECT fileObject = FltObjects->FileObject;
    PRB_FLT_STREAM_CTX sctx = NULL;
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(CompletionContext);

    /* Only a no-intermediate-buffering open can own the stream context. */
    if (!fileObject || !FlagOn(fileObject->Flags, FO_NO_INTERMEDIATE_BUFFERING)) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    if (NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, fileObject,
                                       (PFLT_CONTEXT *)&sctx))) {
        if (sctx->BackingFileObj == fileObject) {
            RbFltSetBypass(sctx, RB_FLT_STREAM_BYPASS_CONCURRENT);
            FltDeleteContext(sctx);
            RbFltReleaseBackingFile(sctx);
        }
        FltReleaseContext(sctx);
    }
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

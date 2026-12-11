/*
 * RAMBlockCache V12 FltMgr Minifilter read-only admission and revocation.
 */
#include "rb_flt_common.h"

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

static VOID RbFltAdmitReadOnlyOpen(PCFLT_RELATED_OBJECTS FltObjects)
{
    PFILE_OBJECT fileObject = FltObjects->FileObject;
    PRB_FLT_STREAM_CTX sctx = NULL;
    FILE_ALIGNMENT_INFORMATION alignment;
    FILE_BASIC_INFORMATION basic;
    FILE_STANDARD_INFORMATION standard;
    FILE_FS_SIZE_INFORMATION size;
    IO_STATUS_BLOCK iosb;
    NTSTATUS status;

    if (!g_RbFlt.Engine ||
        !NT_SUCCESS(FltQueryInformationFile(FltObjects->Instance, fileObject,
            &basic, sizeof(basic), FileBasicInformation, NULL)) ||
        FlagOn(basic.FileAttributes, FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ENCRYPTED |
               FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SPARSE_FILE |
               FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_OFFLINE) ||
        !NT_SUCCESS(FltQueryInformationFile(FltObjects->Instance, fileObject,
            &standard, sizeof(standard), FileStandardInformation, NULL)) ||
        standard.Directory || standard.DeletePending || standard.EndOfFile.QuadPart <= 0 ||
        !NT_SUCCESS(FltQueryInformationFile(FltObjects->Instance, fileObject,
            &alignment, sizeof(alignment), FileAlignmentInformation, NULL)) ||
        !NT_SUCCESS(FltQueryVolumeInformation(FltObjects->Instance, &iosb,
            &size, sizeof(size), FileFsSizeInformation)) || !size.BytesPerSector) {
        return;
    }

    /* The core allocates per-stream index and lock tables outside its data budget. */
    if (InterlockedIncrement(&g_RbFlt.ReadStreams) > RB_FLT_STREAM_LIMIT) {
        InterlockedDecrement(&g_RbFlt.ReadStreams);
        return;
    }
    status = FltAllocateContext(g_RbFlt.Filter, FLT_STREAM_CONTEXT,
                                sizeof(RB_FLT_STREAM_CTX), NonPagedPoolNx,
                                (PFLT_CONTEXT *)&sctx);
    if (!NT_SUCCESS(status)) {
        InterlockedDecrement(&g_RbFlt.ReadStreams);
        return;
    }

    RtlZeroMemory(sctx, sizeof(*sctx));
    sctx->Instance      = FltObjects->Instance;
    sctx->KnownFileSize = standard.EndOfFile.QuadPart;
    sctx->SectorSize    = size.BytesPerSector;
    sctx->AlignmentMask = alignment.AlignmentRequirement;
    sctx->State         = RB_FLT_STREAM_ACTIVE_CACHED;
    sctx->Stream        = rb_stream_create(g_RbFlt.Engine, (rb_u64)(ULONG_PTR)sctx);
    if (sctx->Stream) {
        ObReferenceObject(fileObject);
        sctx->BackingFileObj = fileObject;
        (void)FltSetStreamContext(FltObjects->Instance, fileObject,
                                  FLT_SET_CONTEXT_KEEP_IF_EXISTS, sctx, NULL);
    }
    FltReleaseContext(sctx);
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreCreate(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(FltObjects);
    *CompletionContext = NULL;
    return FLT_PREOP_SUCCESS_WITH_CALLBACK;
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
    if (g_RbFlt.ReadEnabledDefault &&
        InterlockedCompareExchange(&g_RbFlt.Unloading, 0, 0) == 0 &&
        Data->RequestorMode == UserMode && fileObject->ReadAccess &&
        disposition == FILE_OPEN && Data->Iopb->Parameters.Create.ShareAccess == 0 &&
        FlagOn(fileObject->Flags, FO_NO_INTERMEDIATE_BUFFERING) &&
        !FlagOn(fileObject->Flags, FO_SYNCHRONOUS_IO | FO_VOLUME_OPEN) &&
        !FlagOn(options, FILE_DIRECTORY_FILE | FILE_OPEN_FOR_BACKUP_INTENT |
                FILE_OPEN_REPARSE_POINT | FILE_OPEN_BY_FILE_ID) &&
        sections && !sections->DataSectionObject && !sections->ImageSectionObject &&
        !IoIsFileOriginRemote(fileObject) &&
        NT_SUCCESS(FltGetFileSystemType(FltObjects->Instance, &fileSystem)) &&
        fileSystem == FLT_FSTYPE_NTFS && !RbFltCheckDataNameBypass(Data)) {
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
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(CompletionContext);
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
    PRB_FLT_STREAM_CTX sctx = NULL;
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(CompletionContext);

    if (NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                                       (PFLT_CONTEXT *)&sctx))) {
        if (sctx->BackingFileObj == FltObjects->FileObject) {
            RbFltSetBypass(sctx, RB_FLT_STREAM_BYPASS_CONCURRENT);
            FltDeleteContext(sctx);
            RbFltReleaseBackingFile(sctx);
        }
        FltReleaseContext(sctx);
    }
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

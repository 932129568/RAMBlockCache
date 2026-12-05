/*
 * RAMBlockCache V12.1 FltMgr Minifilter — 一致性状态机 + 原生路径/扩展名过滤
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
        return FALSE;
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

VOID NTAPI RbFltStreamCtxCleanup(PFLT_CONTEXT Context, FLT_CONTEXT_TYPE ContextType)
{
    PRB_FLT_STREAM_CTX sctx = (PRB_FLT_STREAM_CTX)Context;
    UNREFERENCED_PARAMETER(ContextType);

    if (sctx->Stream) {
        rb_stream_flush(sctx->Stream, 1);
        rb_stream_destroy(sctx->Stream);
        sctx->Stream = NULL;
    }
    if (sctx->BackingFileObj) {
        ObDereferenceObject(sctx->BackingFileObj);
        sctx->BackingFileObj = NULL;
    }
}

NTSTATUS RbFltTransitionBypass(PRB_FLT_STREAM_CTX ctx, RB_FLT_STREAM_STATE targetState)
{
    if (!ctx) return STATUS_INVALID_PARAMETER;
    ExAcquireFastMutex(&ctx->StateLock);
    InterlockedExchange(&ctx->State, (LONG)targetState);
    if (targetState == RB_FLT_STREAM_BYPASS_MMAP) {
        ctx->PermanentBypass = TRUE;
    }
    if (ctx->Stream) {
        rb_stream_flush(ctx->Stream, 1);
        rb_stream_discard_clean(ctx->Stream);
    }
    if (g_RbFlt.L2Enabled) {
        RbFltL2DropFile(ctx->VolumeId, ctx->FileId);
    }
    ExReleaseFastMutex(&ctx->StateLock);
    return STATUS_SUCCESS;
}

NTSTATUS RbFltEnsureStreamCtx(PFLT_RELATED_OBJECTS FltObjects, PRB_FLT_STREAM_CTX *OutCtx)
{
    PRB_FLT_STREAM_CTX sctx = NULL;
    PRB_FLT_STREAM_CTX existing = NULL;
    FILE_INTERNAL_INFORMATION fid;
    FILE_BASIC_INFORMATION fbi;
    FILE_STANDARD_INFORMATION fsi;
    NTSTATUS st;

    *OutCtx = NULL;
    st = FltGetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                             (PFLT_CONTEXT *)&sctx);
    if (NT_SUCCESS(st) && sctx) {
        *OutCtx = sctx;
        return STATUS_SUCCESS;
    }

    RtlZeroMemory(&fid, sizeof(fid));
    st = FltQueryInformationFile(FltObjects->Instance, FltObjects->FileObject,
                                 &fid, sizeof(fid), FileInternalInformation, NULL);
    if (!NT_SUCCESS(st)) {
        return st;
    }

    RtlZeroMemory(&fbi, sizeof(fbi));
    st = FltQueryInformationFile(FltObjects->Instance, FltObjects->FileObject,
                                 &fbi, sizeof(fbi), FileBasicInformation, NULL);
    if (!NT_SUCCESS(st)) {
        return st;
    }

    RtlZeroMemory(&fsi, sizeof(fsi));
    st = FltQueryInformationFile(FltObjects->Instance, FltObjects->FileObject,
                                 &fsi, sizeof(fsi), FileStandardInformation, NULL);
    if (!NT_SUCCESS(st)) {
        fsi.EndOfFile.QuadPart = 0;
    }

    st = FltAllocateContext(g_RbFlt.Filter, FLT_STREAM_CONTEXT,
                            sizeof(RB_FLT_STREAM_CTX), NonPagedPoolNx,
                            (PFLT_CONTEXT *)&sctx);
    if (!NT_SUCCESS(st) || !sctx) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(sctx, sizeof(*sctx));
    ExInitializeFastMutex(&sctx->StateLock);
    sctx->Instance      = FltObjects->Instance;
    sctx->VolumeId      = (ULONG64)(ULONG_PTR)FltObjects->Volume;
    sctx->FileId        = (ULONG64)fid.IndexNumber.QuadPart;
    sctx->KnownFileSize = fsi.EndOfFile.QuadPart;
    sctx->State         = RB_FLT_STREAM_ACTIVE_CACHED;

    if (FlagOn(fbi.FileAttributes,
               FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ENCRYPTED |
               FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SPARSE_FILE)) {
        sctx->PermanentBypass = TRUE;
        sctx->State = RB_FLT_STREAM_BYPASS_CONCURRENT;
    } else if (g_RbFlt.Engine) {
        ObReferenceObject(FltObjects->FileObject);
        sctx->BackingFileObj = FltObjects->FileObject;
        sctx->Stream = rb_stream_create(g_RbFlt.Engine, (rb_u64)(ULONG_PTR)sctx);
        if (!sctx->Stream) {
            sctx->PermanentBypass = TRUE;
            sctx->State = RB_FLT_STREAM_BYPASS_CONCURRENT;
        }
    }

    st = FltSetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                             FLT_SET_CONTEXT_KEEP_IF_EXISTS, sctx,
                             (PFLT_CONTEXT *)&existing);
    if (st == STATUS_FLT_CONTEXT_ALREADY_DEFINED && existing) {
        FltReleaseContext(sctx);
        *OutCtx = existing;
        return STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(st)) {
        FltReleaseContext(sctx);
        return st;
    }
    *OutCtx = sctx;
    return STATUS_SUCCESS;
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
    PRB_FLT_STREAM_CTX sctx = NULL;
    BOOLEAN isDir = FALSE;
    ACCESS_MASK access;
    ULONG createOpts;
    UNREFERENCED_PARAMETER(CompletionContext);

    if (FlagOn(Flags, FLTFL_POST_OPERATION_DRAINING) ||
        !NT_SUCCESS(Data->IoStatus.Status) ||
        Data->IoStatus.Status == STATUS_REPARSE) {
        return FLT_POSTOP_FINISHED_PROCESSING;
    }
    if (NT_SUCCESS(FltIsDirectory(FltObjects->FileObject, FltObjects->Instance, &isDir)) && isDir) {
        return FLT_POSTOP_FINISHED_PROCESSING;
    }
    if (!NT_SUCCESS(RbFltEnsureStreamCtx(FltObjects, &sctx)) || !sctx) {
        return FLT_POSTOP_FINISHED_PROCESSING;
    }

    createOpts = Data->Iopb->Parameters.Create.Options & 0x00FFFFFFu;
    if (FlagOn(createOpts, FILE_DELETE_ON_CLOSE | FILE_OPEN_FOR_BACKUP_INTENT) ||
        IoIsFileOriginRemote(FltObjects->FileObject) ||
        RbFltCheckDataNameBypass(Data)) {
        RbFltTransitionBypass(sctx, RB_FLT_STREAM_BYPASS_CONCURRENT);
        FltReleaseContext(sctx);
        return FLT_POSTOP_FINISHED_PROCESSING;
    }

    if (Data->Iopb->Parameters.Create.SecurityContext) {
        access = Data->Iopb->Parameters.Create.SecurityContext->DesiredAccess;
        if (FlagOn(access, FILE_WRITE_DATA | FILE_APPEND_DATA | GENERIC_WRITE)) {
            if (InterlockedIncrement(&sctx->OpenWriteCount) > 1) {
                RbFltTransitionBypass(sctx, RB_FLT_STREAM_BYPASS_CONCURRENT);
            }
        }
    }

    FltReleaseContext(sctx);
    return FLT_POSTOP_FINISHED_PROCESSING;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreAcquireSectionSync(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    PRB_FLT_STREAM_CTX sctx = NULL;
    UNREFERENCED_PARAMETER(CompletionContext);

    if (Data->Iopb->Parameters.AcquireForSectionSynchronization.SyncType != SyncTypeCreateSection) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    if (NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                                       (PFLT_CONTEXT *)&sctx)) && sctx) {
        InterlockedIncrement(&sctx->ActiveSectionCount);
        RbFltTransitionBypass(sctx, RB_FLT_STREAM_BYPASS_MMAP);
        FltReleaseContext(sctx);
    }
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreFsctl(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    ULONG code = Data->Iopb->Parameters.FileSystemControl.Common.FsControlCode;
    PRB_FLT_STREAM_CTX sctx = NULL;
    UNREFERENCED_PARAMETER(CompletionContext);

    if (code == FSCTL_REQUEST_OPLOCK ||
        code == FSCTL_REQUEST_OPLOCK_LEVEL_1 ||
        code == FSCTL_REQUEST_OPLOCK_LEVEL_2 ||
        code == FSCTL_REQUEST_BATCH_OPLOCK ||
        code == FSCTL_OPLOCK_BREAK_ACKNOWLEDGE ||
        code == FSCTL_OPLOCK_BREAK_NOTIFY) {
        if (NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                                           (PFLT_CONTEXT *)&sctx)) && sctx) {
            RbFltTransitionBypass(sctx, RB_FLT_STREAM_BYPASS_CONCURRENT);
            FltReleaseContext(sctx);
        }
    }
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreSetInfo(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    FILE_INFORMATION_CLASS fic = Data->Iopb->Parameters.SetFileInformation.FileInformationClass;
    PRB_FLT_STREAM_CTX sctx = NULL;
    *CompletionContext = NULL;

    if (fic != FileEndOfFileInformation &&
        fic != FileAllocationInformation &&
        fic != FileValidDataLengthInformation &&
        fic != FileDispositionInformation &&
        fic != FileDispositionInformationEx &&
        fic != FileRenameInformation &&
        fic != FileRenameInformationEx) {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    if (NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                                       (PFLT_CONTEXT *)&sctx)) && sctx) {
        InterlockedIncrement(&sctx->MutatingDepth);
        InterlockedExchange(&sctx->State, RB_FLT_STREAM_MUTATING);
        if (fic == FileEndOfFileInformation &&
            Data->Iopb->Parameters.SetFileInformation.InfoBuffer &&
            Data->Iopb->Parameters.SetFileInformation.Length >= sizeof(FILE_END_OF_FILE_INFORMATION)) {
            PFILE_END_OF_FILE_INFORMATION eofInfo =
                (PFILE_END_OF_FILE_INFORMATION)Data->Iopb->Parameters.SetFileInformation.InfoBuffer;
            sctx->KnownFileSize = eofInfo->EndOfFile.QuadPart;
        }
        if (sctx->Stream) {
            /* [FIX 2026-12-06 338-compile] rb_stream_view_begin 不存在；
             * cache_read.c:298 的真实 API 是 rb_stream_set_view_mutating(s, v)。 */
            rb_stream_set_view_mutating(sctx->Stream, 1);
            rb_stream_flush(sctx->Stream, 1);
            rb_stream_discard_clean(sctx->Stream);
        }
        if (g_RbFlt.L2Enabled) {
            RbFltL2DropFile(sctx->VolumeId, sctx->FileId);
        }
        *CompletionContext = sctx;
        return FLT_PREOP_SUCCESS_WITH_CALLBACK;
    }
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

FLT_POSTOP_CALLBACK_STATUS FLTAPI RbFltPostSetInfo(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects,
    PVOID CompletionContext, FLT_POST_OPERATION_FLAGS Flags)
{
    PRB_FLT_STREAM_CTX sctx = (PRB_FLT_STREAM_CTX)CompletionContext;
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(Flags);

    if (sctx) {
        if (sctx->Stream) {
            rb_stream_view_gen_bump(sctx->Stream);
            /* [FIX 2026-12-06 338-compile] rb_stream_view_end 不存在，对应清 0。 */
            rb_stream_set_view_mutating(sctx->Stream, 0);
        }
        if (InterlockedDecrement(&sctx->MutatingDepth) == 0 && !sctx->PermanentBypass) {
            InterlockedCompareExchange(&sctx->State,
                                       RB_FLT_STREAM_ACTIVE_CACHED,
                                       RB_FLT_STREAM_MUTATING);
        }
        FltReleaseContext(sctx);
    }
    return FLT_POSTOP_FINISHED_PROCESSING;
}

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreCleanup(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext)
{
    PRB_FLT_STREAM_CTX sctx = NULL;
    UNREFERENCED_PARAMETER(CompletionContext);

    if (NT_SUCCESS(FltGetStreamContext(FltObjects->Instance, FltObjects->FileObject,
                                       (PFLT_CONTEXT *)&sctx)) && sctx) {
        if (Data->Iopb->TargetFileObject && Data->Iopb->TargetFileObject->WriteAccess) {
            if (InterlockedDecrement(&sctx->OpenWriteCount) <= 0) {
                InterlockedExchange(&sctx->OpenWriteCount, 0);
            }
        }
        FltReleaseContext(sctx);
    }
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

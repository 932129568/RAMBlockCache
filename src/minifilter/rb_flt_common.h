/*
 * RAMBlockCache V12 FltMgr Minifilter contracts.
 * The enabled data path is a bounded RAM read cache for admitted NTFS opens.
 */
#ifndef RB_FLT_COMMON_H
#define RB_FLT_COMMON_H

#include <fltKernel.h>
#include <ntstrsafe.h>
#include "../core/cache.h"
#ifdef RB_V13_LAB
#include "rb_read_target.h"
#endif

/* Four octets, most significant first. Must match this minifilter's INF. */
#ifndef RB_FLT_PACKAGE_VERSION
#define RB_FLT_PACKAGE_VERSION 0x0C00000Cu
#endif

#define RB_FLT_POOL_TAG        'tlFR'   /* 'RFlt' */
#define RB_FLT_FILL_MAX_LEN    (1u << 20)
#define RB_FLT_FILL_POOL_CAP   (64u << 20)
#define RB_FLT_FASTIO_MAX_LEN  65536u   /* Maximum admitted read and per-read quota charge */
#define RB_FLT_STAGE_SMALL    4096u
#define RB_FLT_STAGE_MEDIUM   16384u
#define RB_FLT_STREAM_LIMIT    64
#ifdef RB_V13_LAB
#define RB_FLT_PORT_NAME       L"\\RAMBlockCacheV13FltPort"
#else
#define RB_FLT_PORT_NAME       L"\\RAMBlockCacheFltPort"
#endif
#define RB_FLT_L2_BLOCK_SIZE   65536u
#define RB_FLT_L2_INDEX_SLOTS  65536u   /* 覆盖 4GB L2 数据块 */
#define RB_FLT_L2_STRIPES      16u
#define RB_FLT_L2_MAGIC        0x324C4252u  /* 'RBL2' */
#define RB_FLT_PREF_MIN        (256u << 10)
#define RB_FLT_PREF_MID        (512u << 10)
#define RB_FLT_PREF_MAX        (1024u << 10)
#define RB_FLT_EXCL_PREFIX_LEN 128
#define RB_FLT_MAX_CPUS        64u

typedef enum _RB_FLT_STAGE_CLASS {
    RbFltStageSmall,
    RbFltStageMedium,
    RbFltStageLarge,
    RbFltStageCount
} RB_FLT_STAGE_CLASS;

/* 四态流一致性状态机 */
typedef enum _RB_FLT_STREAM_STATE {
    RB_FLT_STREAM_ACTIVE_CACHED     = 0,
    RB_FLT_STREAM_MUTATING          = 1,
    RB_FLT_STREAM_BYPASS_MMAP       = 2,
    RB_FLT_STREAM_BYPASS_CONCURRENT = 3
} RB_FLT_STREAM_STATE;

typedef enum _RB_FLT_PORT_CMD {
    RB_FLT_CMD_GET_STATS  = 1,
    RB_FLT_CMD_GET_CONFIG = 2,
    RB_FLT_CMD_SET_CONFIG = 3,
    RB_FLT_CMD_FLUSH_ALL  = 4,
    RB_FLT_CMD_SET_EXCL   = 5,
    RB_FLT_CMD_SHRINK     = 6,
    RB_FLT_CMD_GET_ADMISSION = 7
} RB_FLT_PORT_CMD;

typedef enum _RB_FLT_ADMISSION_COUNTER {
    RbFltDiagOpenOptions,
    RbFltDiagOpenSections,
    RbFltDiagOpenFilesystem,
    RbFltDiagOpenName,
    RbFltDiagOpenMetadata,
    RbFltDiagOpenCapacity,
    RbFltDiagOpenAllocation,
    RbFltDiagOpenContext,
    RbFltDiagOpenAdmitted,
    RbFltDiagReadFlags,
    RbFltDiagReadRange,
    RbFltDiagReadContext,
    RbFltDiagReadStream,
    RbFltDiagReadBuffer,
    RbFltDiagOpenBasic,
    RbFltDiagOpenAttributes,
    RbFltDiagOpenStandard,
    RbFltDiagOpenFileState,
    RbFltDiagOpenAlignment,
    RbFltDiagOpenVolume,
    RbFltDiagReadNoFullBlock,
    RbFltDiagOpenSectionPointersMissing,
    RbFltDiagOpenDataSection,
    RbFltDiagOpenImageSection,
#ifdef RB_V13_LAB
    RbFltDiagReadOnlyDiskRejected,
    RbFltDiagReadOnlyFsRejected,
    RbFltDiagReadOnlyVerified,
    RbFltDiagReadOnlyData,
    RbFltDiagSectionRevoked,
    RbFltDiagStreamsNow,
    RbFltDiagFillBytesNow,
    RbFltDiagOwnedPinsNow,
#endif
    RbFltDiagCount
} RB_FLT_ADMISSION_COUNTER;

typedef struct _RB_FLT_PORT_CFG {
    ULONG Version;
    ULONG CacheSizeMB;
    ULONG BlockSize;
    ULONG WriteBackDefault;
    ULONG L2Enabled;
    ULONG ReadEnabled;
    ULONG WriteEnabled;
    ULONG PrefetchEnabled;
    ULONG FlushIntervalMs;
} RB_FLT_PORT_CFG, *PRB_FLT_PORT_CFG;

typedef struct _RB_FLT_PORT_STATS {
    ULONG64 ReadReq;
    ULONG64 ReadHit;
    ULONG64 FastIoHits;
    ULONG64 WriteReq;
    ULONG64 DirtyBytes;
    ULONG64 CacheBytes;
    ULONG64 L2Hits;
    ULONG64 L2Promotes;
    ULONG64 PrefetchIssued;
    ULONG64 VdlPassthroughs;
    ULONG64 LowMemTrims;
    ULONG64 ReadHitBytes;
} RB_FLT_PORT_STATS, *PRB_FLT_PORT_STATS;

typedef struct _RB_FLT_PORT_MSG {
    ULONG Command;
    ULONG Status;
    union {
        RB_FLT_PORT_CFG   Config;
        RB_FLT_PORT_STATS Stats;
        WCHAR             ExcludePrefix[RB_FLT_EXCL_PREFIX_LEN];
        ULONG             ShrinkPct;
        ULONG64           Admission[RbFltDiagCount];
    } u;
} RB_FLT_PORT_MSG, *PRB_FLT_PORT_MSG;
C_ASSERT(sizeof(RB_FLT_PORT_MSG) == 264);
C_ASSERT(FIELD_OFFSET(RB_FLT_PORT_MSG, u) == 8);

/* 64B 独占缓存行 per-CPU 统计槽，消除多核伪共享 */
typedef struct DECLSPEC_ALIGN(64) _RB_FLT_CPU_SLOT {
    volatile LONG64 FastIoHits;
    volatile LONG64 L2Hits;
    volatile LONG64 PrefetchIssued;
    volatile LONG64 ReadRequests;
    volatile LONG64 L1Hits;
    volatile LONG64 L1HitBytes;
    UCHAR           Pad[16];
} RB_FLT_CPU_SLOT;
C_ASSERT(sizeof(RB_FLT_CPU_SLOT) == 64);

typedef struct _RB_FLT_STREAM_CTX {
    volatile LONG   State;
    BOOLEAN         PermanentBypass;
    LONGLONG        KnownFileSize;
    ULONG           SectorSize;
    ULONG           AlignmentMask;
    LONGLONG        LastReadEnd;
    volatile LONG   SeqStreak;
    volatile LONG   PrefetchInFlight;
    PFLT_INSTANCE   Instance;
    PFILE_OBJECT    BackingFileObj;
    rb_stream      *Stream;
    ULONG64         VolumeId;
    ULONG64         FileId;
} RB_FLT_STREAM_CTX, *PRB_FLT_STREAM_CTX;

typedef struct _RB_FLT_INSTANCE_CTX {
    PFLT_INSTANCE   Instance;
    ULONG64         VolumeId;
    BOOLEAN         ReadEnabled;
    BOOLEAN         WriteEnabled;
    BOOLEAN         WriteBack;
} RB_FLT_INSTANCE_CTX, *PRB_FLT_INSTANCE_CTX;

typedef struct _RB_FLT_READ_FILL_CTX {
    PRB_FLT_STREAM_CTX    StreamCtx;
    rb_u64                Gen;
    LONGLONG              FillOffset;
    ULONG                 ReadLength;
    ULONG                 FillPrefix;
    ULONG                 FillLength;
    PVOID                 TmpBuf;
#ifdef RB_V13_LAB
    RB_READ_TARGET        Target;
#endif
    PNPAGED_LOOKASIDE_LIST StageList;
} RB_FLT_READ_FILL_CTX, *PRB_FLT_READ_FILL_CTX;

typedef struct _RB_FLT_GLOB {
    PFLT_FILTER           Filter;
    PFLT_PORT             ServerPort;
    PFLT_PORT             ClientPort;
    rb_engine            *Engine;
    volatile LONG         Unloading;
    volatile LONG         FillInFlightBytes;
    volatile LONG         ReadStreams;
    volatile LONG         LowMemActive;
#ifdef RB_V13_LAB
    BOOLEAN               ReadOnlyVolumeLab;
    volatile LONG         OwnedPins;
#endif
    volatile LONG64       Admission[RbFltDiagCount];
    volatile LONG64       L2Promotes;
    volatile LONG64       VdlPassthroughs;
    volatile LONG64       LowMemTrims;
    RB_FLT_CPU_SLOT       CpuSlots[RB_FLT_MAX_CPUS];
    ULONG                 CacheSizeMB;
    ULONG                 BlockSize;
    ULONG                 FlushIntervalMs;
    BOOLEAN               WriteBackDefault;
    BOOLEAN               ReadEnabledDefault;
    BOOLEAN               WriteEnabledDefault;
    BOOLEAN               PrefetchEnabled;
    BOOLEAN               L2Enabled;
    WCHAR                 ExcludePrefix[RB_FLT_EXCL_PREFIX_LEN];
    KEVENT                FlushWake;
    KEVENT                FlushStop;
    PKEVENT               LowMemEvent;
    HANDLE                LowMemHandle;
    PETHREAD              FlushThread;
    NPAGED_LOOKASIDE_LIST FillCtxLa;
    NPAGED_LOOKASIDE_LIST ReadStageLa[RbFltStageCount];
} RB_FLT_GLOB;

extern RB_FLT_GLOB g_RbFlt;

static __inline VOID RbFltCountAdmission(RB_FLT_ADMISSION_COUNTER counter)
{
    if (g_RbFlt.ServerPort) {
        InterlockedIncrement64(&g_RbFlt.Admission[counter]);
    }
}

static __inline ULONG RbFltCpuIdx(VOID)
{
    return KeGetCurrentProcessorNumberEx(NULL) % RB_FLT_MAX_CPUS;
}

/* 引擎回调 */
int RbFltWritebackCb(void *ctx, rb_u64 file_id, rb_u64 off, const void *data, size_t len);
int RbFltReadbackCb(void *ctx, rb_u64 file_id, rb_u64 off, void *buf, size_t len);

/* 控制面通信端口（rb_flt_port.c） */
NTSTATUS RbFltPortInit(VOID);
VOID     RbFltPortShutdown(VOID);

/* 16 路分片 + 跨重启持久化 L2（rb_flt_l2.c） */
NTSTATUS RbFltL2Init(PCWSTR ContainerPath, ULONG64 MaxBytes);
VOID     RbFltL2Shutdown(VOID);
BOOLEAN  RbFltL2Lookup(ULONG64 VolumeId, ULONG64 FileId, ULONG64 Offset, PVOID OutBuf, ULONG Len);
VOID     RbFltL2Promote(ULONG64 VolumeId, ULONG64 FileId, ULONG64 Offset, const VOID *Data, ULONG Len);
VOID     RbFltL2DropFile(ULONG64 VolumeId, ULONG64 FileId);

/* 自适应顺序预读引擎（rb_flt_pref.c） */
VOID RbFltMaybePrefetch(PRB_FLT_STREAM_CTX sctx, LONGLONG off, ULONG len);

/* 上下文与一致性回调（rb_flt_ctx.c） */
VOID NTAPI RbFltStreamCtxCleanup(PFLT_CONTEXT Context, FLT_CONTEXT_TYPE ContextType);
VOID NTAPI RbFltInstanceCtxCleanup(PFLT_CONTEXT Context, FLT_CONTEXT_TYPE ContextType);
VOID RbFltRevokeStreamCache(PCFLT_RELATED_OBJECTS FltObjects, RB_FLT_STREAM_STATE state);
#ifdef RB_V13_LAB
BOOLEAN RbFltVerifyOwnerSections(PRB_FLT_STREAM_CTX sctx, PFILE_OBJECT fileObject);
#endif

FLT_POSTOP_CALLBACK_STATUS FLTAPI RbFltPostCreate(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects,
    PVOID CompletionContext, FLT_POST_OPERATION_FLAGS Flags);
FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreAcquireSectionSync(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);
FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreFsctl(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);
FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreSetInfo(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);
FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreLockControl(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);
FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreCleanup(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);

/* 数据路径回调（rb_flt_io.c） */
FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreRead(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);
FLT_POSTOP_CALLBACK_STATUS FLTAPI RbFltPostRead(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects,
    PVOID CompletionContext, FLT_POST_OPERATION_FLAGS Flags);
FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreWrite(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);
FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreFlush(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);

#endif /* RB_FLT_COMMON_H */

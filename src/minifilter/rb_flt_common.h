/*
 * RAMBlockCache V12 FltMgr Minifilter — 公共类型、状态机、控制端口与 L2 持久缓存契约
 *
 * 核心设计原则：
 *   1) 位于 Ntfs.sys 之上（FltMgr 微过滤驱动），拦截用户态非分页 Read/Write；
 *   2) 所有 FLTFL_CALLBACK_DATA_PAGING_IO 一律 FLT_PREOP_SUCCESS_NO_CALLBACK 透传，
 *      彻底脱离 CcMapAndRead / MmAccessFault 的私有 UserEvent 生命周期；
 *   3) 统一 FastIo -> FLT_PREOP_DISALLOW_FASTIO 转为标准 IRP 路径；
 *   4) 四态 FLT_STREAM_CONTEXT 状态机封死 mmap / Oplock / 多写者 / 改名截断 / VDL 扩展竞态；
 *   5) FltCreateCommunicationPort (\RAMBlockCacheFltPort) 对接控制面；
 *   6) L2 持久缓存按 (VolumeId, FileId, FileOffset) 索引并带 CRC32 校验；
 *   7) 底层全量复用 src/core/（rb_engine / rb_stream / rb_read_try_cache / rb_write_ex）。
 */
#ifndef RB_FLT_COMMON_H
#define RB_FLT_COMMON_H

#include <fltKernel.h>
#include <ntstrsafe.h>
#include "../core/cache.h"
#include "../common/version.h"

#define RB_FLT_POOL_TAG        'tlFR'   /* 'RFlt' */
#define RB_FLT_FILL_MAX_LEN    (1u << 20)
#define RB_FLT_FILL_POOL_CAP   (32u << 20)
#define RB_FLT_PORT_NAME       L"\\RAMBlockCacheFltPort"
#define RB_FLT_L2_BLOCK_SIZE   65536u
#define RB_FLT_L2_INDEX_SLOTS  4096u

/* 四态流一致性状态机 */
typedef enum _RB_FLT_STREAM_STATE {
    RB_FLT_STREAM_ACTIVE_CACHED     = 0,  /* 允许同步命中/回填/回写 */
    RB_FLT_STREAM_MUTATING          = 1,  /* PreSetInfo 窗口：透传并禁回填 */
    RB_FLT_STREAM_BYPASS_MMAP       = 2,  /* 活动 mmap 映射：刷脏+清缓存后永久透传至 CLOSE */
    RB_FLT_STREAM_BYPASS_CONCURRENT = 3   /* 多写者/网络共享/Oplock：刷脏+清缓存后透传 */
} RB_FLT_STREAM_STATE;

/* 控制面端口命令（用户态 via FilterConnectCommunicationPort / FilterSendMessage） */
typedef enum _RB_FLT_PORT_CMD {
    RB_FLT_CMD_GET_STATS  = 1,
    RB_FLT_CMD_GET_CONFIG = 2,
    RB_FLT_CMD_SET_CONFIG = 3,
    RB_FLT_CMD_FLUSH_ALL  = 4
} RB_FLT_PORT_CMD;

typedef struct _RB_FLT_PORT_CFG {
    ULONG Version;
    ULONG CacheSizeMB;
    ULONG BlockSize;
    ULONG WriteBackDefault;
    ULONG L2Enabled;
    ULONG ReadEnabled;
    ULONG WriteEnabled;
} RB_FLT_PORT_CFG, *PRB_FLT_PORT_CFG;

typedef struct _RB_FLT_PORT_STATS {
    ULONG64 ReadReq;
    ULONG64 ReadHit;
    ULONG64 WriteReq;
    ULONG64 DirtyBytes;
    ULONG64 CacheBytes;
    ULONG64 L2Hits;
    ULONG64 L2Promotes;
    ULONG64 VdlPassthroughs;
} RB_FLT_PORT_STATS, *PRB_FLT_PORT_STATS;

typedef struct _RB_FLT_PORT_MSG {
    ULONG Command;
    ULONG Status;
    union {
        RB_FLT_PORT_CFG   Config;
        RB_FLT_PORT_STATS Stats;
    } u;
} RB_FLT_PORT_MSG, *PRB_FLT_PORT_MSG;

typedef struct _RB_FLT_STREAM_CTX {
    volatile LONG   State;              /* RB_FLT_STREAM_STATE */
    volatile LONG   OpenWriteCount;     /* 持写权限打开的句柄数 */
    volatile LONG   ActiveSectionCount; /* 活动 Section 映射计数 */
    volatile LONG   MutatingDepth;      /* SetInformation 变更窗嵌套深度 */
    BOOLEAN         PermanentBypass;    /* 特殊/加密/稀疏/远程/曾可写 mmap 文件 */
    LONGLONG        KnownFileSize;      /* VDL/EOF 保护：超出此偏移的写透传交由 NTFS 扩展 */
    PFLT_INSTANCE   Instance;
    PFILE_OBJECT    BackingFileObj;     /* 供 FltReadFile/FltWriteFile 下发（引用持有） */
    rb_stream      *Stream;             /* 复用 src/core/ rb_stream */
    ULONG64         VolumeId;
    ULONG64         FileId;
    FAST_MUTEX      StateLock;
} RB_FLT_STREAM_CTX, *PRB_FLT_STREAM_CTX;

typedef struct _RB_FLT_INSTANCE_CTX {
    PFLT_INSTANCE   Instance;
    ULONG64         VolumeId;
    BOOLEAN         ReadEnabled;
    BOOLEAN         WriteEnabled;
    BOOLEAN         WriteBack;
} RB_FLT_INSTANCE_CTX, *PRB_FLT_INSTANCE_CTX;

typedef struct _RB_FLT_READ_FILL_CTX {
    PFLT_GENERIC_WORKITEM WorkItem;
    PFLT_INSTANCE         Instance;
    PRB_FLT_STREAM_CTX    StreamCtx;
    rb_u64                Gen;
    LONGLONG              Offset;
    ULONG                 Len;
    PVOID                 TmpBuf;
} RB_FLT_READ_FILL_CTX, *PRB_FLT_READ_FILL_CTX;

typedef struct _RB_FLT_GLOB {
    PFLT_FILTER           Filter;
    PFLT_PORT             ServerPort;
    PFLT_PORT             ClientPort;
    rb_engine            *Engine;
    volatile LONG         Unloading;
    volatile LONG         FillInFlightBytes;
    volatile LONG64       L2Hits;
    volatile LONG64       L2Promotes;
    volatile LONG64       VdlPassthroughs;
    ULONG                 CacheSizeMB;
    ULONG                 BlockSize;
    BOOLEAN               WriteBackDefault;
    BOOLEAN               ReadEnabledDefault;
    BOOLEAN               WriteEnabledDefault;
    BOOLEAN               L2Enabled;
    NPAGED_LOOKASIDE_LIST FillCtxLa;
} RB_FLT_GLOB;

extern RB_FLT_GLOB g_RbFlt;

/* 引擎回调（通过 FltReadFile / FltWriteFile 免疫重入） */
int RbFltWritebackCb(void *ctx, rb_u64 file_id, rb_u64 off, const void *data, size_t len);
int RbFltReadbackCb(void *ctx, rb_u64 file_id, rb_u64 off, void *buf, size_t len);

/* 控制面通信端口（rb_flt_port.c） */
NTSTATUS RbFltPortInit(VOID);
VOID     RbFltPortShutdown(VOID);

/* L2 持久缓存（rb_flt_l2.c） */
NTSTATUS RbFltL2Init(PCWSTR ContainerPath, ULONG64 MaxBytes);
VOID     RbFltL2Shutdown(VOID);
BOOLEAN  RbFltL2Lookup(ULONG64 VolumeId, ULONG64 FileId, ULONG64 Offset, PVOID OutBuf, ULONG Len);
VOID     RbFltL2Promote(ULONG64 VolumeId, ULONG64 FileId, ULONG64 Offset, const VOID *Data, ULONG Len);
VOID     RbFltL2DropFile(ULONG64 VolumeId, ULONG64 FileId);

/* 上下文与一致性回调（rb_flt_ctx.c） */
VOID NTAPI RbFltStreamCtxCleanup(PFLT_CONTEXT Context, FLT_CONTEXT_TYPE ContextType);
VOID NTAPI RbFltInstanceCtxCleanup(PFLT_CONTEXT Context, FLT_CONTEXT_TYPE ContextType);
NTSTATUS RbFltEnsureStreamCtx(PFLT_RELATED_OBJECTS FltObjects, PRB_FLT_STREAM_CTX *OutCtx);
NTSTATUS RbFltTransitionBypass(PRB_FLT_STREAM_CTX ctx, RB_FLT_STREAM_STATE targetState);

FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreCreate(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);
FLT_POSTOP_CALLBACK_STATUS FLTAPI RbFltPostCreate(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects,
    PVOID CompletionContext, FLT_POST_OPERATION_FLAGS Flags);
FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreAcquireSectionSync(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);
FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreFsctl(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);
FLT_PREOP_CALLBACK_STATUS FLTAPI RbFltPreSetInfo(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects, PVOID *CompletionContext);
FLT_POSTOP_CALLBACK_STATUS FLTAPI RbFltPostSetInfo(
    PFLT_CALLBACK_DATA Data, PCFLT_RELATED_OBJECTS FltObjects,
    PVOID CompletionContext, FLT_POST_OPERATION_FLAGS Flags);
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

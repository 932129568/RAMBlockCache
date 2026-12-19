import * as z from 'zod/mini';
import { RB_CONFIG_FIELDS, type RbConfig } from './rb-config.generated';

/* ---------------- 应答结构校验 ---------------- */

export const versionSchema = z.object({
  ProtocolVersion: z.number(),
  Major: z.number(),
  Minor: z.number(),
  Build: z.number(),
  IsBlockFilter: z.number(),
  Reserved: z.number(),
  DriverFlags: z.number(),
  Name: z.string(),
  TestSigned: z.number(),
  Reserved2: z.number(),
  Signer: z.string(),
});

export const volumeInfoSchema = z.object({
  Letter: z.string(),
  Attached: z.number(),
  ReadEnabled: z.number(),
  WriteEnabled: z.number(),
  IsSystem: z.number(),
  CapacityMB: z.number(),
  FreeMB: z.number(),
  Bound: z.number(),
  WriteMode: z.number(),
  LogicalSectorBytes: z.number(),
  PhysicalSectorBytes: z.number(),
});

export const volumeListSchema = z.object({
  Count: z.number(),
  Items: z.array(volumeInfoSchema),
});

/**
 * 统计结构较大且持续追加字段，这里只强约束消费字段，
 * 其余字段用 looseObject 放行，避免"协议新增字段即前端白屏"。
 * 需要新增消费字段时，必须同时在此处补充声明。
 */
export const statsSchema = z.looseObject({
  ReadReq: z.number(),
  ReadHit: z.number(),
  ReadBytes: z.number(),
  ReadHitBytes: z.number(),
  WriteBytes: z._default(z.number(), 0),
  WriteCached: z._default(z.number(), 0),
  WbFlush: z._default(z.number(), 0),
  WbBytes: z._default(z.number(), 0),
  EvictBytes: z._default(z.number(), 0),
  ChunkCount: z._default(z.number(), 0),
  IdleReclaimBytes: z._default(z.number(), 0),
  PeakBytes: z._default(z.number(), 0),
  StripeRead: z._default(z.array(z.number()).check(z.maxLength(64)), () => []),
  StripeWrite: z._default(z.array(z.number()).check(z.maxLength(64)), () => []),
  StripeCount: z._default(z.int().check(z.gte(0), z.lte(64)), 0),
  CurBytes: z.number(),
  DirtyBytes: z.number(),
  Enabled: z.number(),
  SafeMode: z.number(),
  PanicActive: z.number(),
  EffectiveCacheMB: z.number(),
  PressureLevel: z.optional(z.int().check(z.gte(0))),
  DynamicLimitMB: z.optional(z.number().check(z.gte(0))),
  AvailablePhysMB: z.optional(z.number().check(z.gte(0))),
  CacheReadLatencyUs: z.number(),
  DiskReadLatencyUs: z.number(),
  // [U1 2026-11-06] 读延迟分位数（消费字段落地即入强约束）
  CacheReadLatP50Us: z.number(),
  CacheReadLatP95Us: z.number(),
  CacheReadLatP99Us: z.number(),
  DiskReadLatP50Us: z.number(),
  DiskReadLatP95Us: z.number(),
  DiskReadLatP99Us: z.number(),
  // [F2 2026-11-06] TRIM 计数（状态页消费）
  TrimCount: z.number(),
  // [83 2026-11-07] 几何重建统计：旧驱动短回包无这些字段，default(0) 防白屏
  EngineBlockSize: z._default(z.number(), 0),
  GeometryRebuildCount: z._default(z.number(), 0),
  GeometryRebuildLastStatus: z._default(z.number(), 0),
  GeometryRebuildInProgress: z._default(z.number(), 0),
  LastGeometryRebuildUtc: z._default(z.number(), 0),
});

export const eventListSchema = z.object({
  Cursor: z.number(),
  Count: z.number(),
  Reserved: z.number(),
  Items: z.array(
    z.object({
      Seq: z.number(),
      OpType: z.number(),
      Percent: z.number(),
      Cancelable: z.number(),
      Phase: z.number(),
      RecoveredBytes: z.number(),
      StageText: z.string(),
    }),
  ),
});

export const logListSchema = z.object({
  Count: z.number(),
  Cursor: z.number(),
  Items: z.array(
    z.object({
      Ticks: z.number(),
      Level: z.number(),
      Src: z.number(),
      Status: z.number(),
      Text: z.string(),
    }),
  ),
});

export const configSchema = z.looseObject({
  Enabled: z.number(),
  WriteBack: z.number(),
  CacheSizeMB: z.number(),
  BlockSize: z.number(),
  // [F1 2026-11-06 / 旧桥接兼容] TinyLFU 是 RB_CONFIG 末尾纯追加字段：新桥接的
  // decodeConfig 恒定回传（旧驱动回包按 0=OFF 兜底），但「新前端 + 旧桥接进程」混跑时
  // 旧 decodeConfig 不含该字段，必填 z.number() 会让整页报 DECODE 失败（本次 Bug 现象）。
  // 取 0=OFF 缺省，与驱动 RB_DEFAULT_TINYLFU=0 一致。取舍：字段真缺失时不再报错而是
  // 按 OFF 处理，故仅放宽这一个末尾纯追加字段，其余 4 个必填字段保持强校验。
  TinyLFU: z._default(z.number(), 0),
});

/** A write receipt substitutes for a read, so it must carry the complete configuration. */
export const appliedConfigSchema = z.object(Object.fromEntries(
  RB_CONFIG_FIELDS.map(({ name, kind }) => [
    name,
    kind === 'u32' ? z.uint32() : z.array(z.string()),
  ]),
)) as unknown as z.ZodMiniType<RbConfig>;

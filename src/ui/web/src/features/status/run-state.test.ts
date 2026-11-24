// src/ui/web/src/features/status/run-state.test.ts
//
// 「一句话运行态」的判据网：每个分支都是一次真实数据组合的断言。
// 重点不是覆盖率，而是钉住三件事：
//   1. 异常高于一切（熔断/安全模式/总开关/未接管 必须各自可辨识）；
//   2. 有历史命中计数但当前零占用时，结论必须是「没有收益」，不是「加速中」；
//   3. 文案里的数字来自传入 stats，不是硬编码（改数据必须改结论）。

import { describe, expect, it } from 'vitest';
import type { RbStats } from '@protocol/types';
import { deriveRunState, hitRateBytes, hitRateCount } from './run-state';

/** 一份"驱动全零"基底：本机实测的形态（引擎计数器全 0） */
const ZERO: RbStats = {
  ReadReq: 0,
  ReadHit: 0,
  ReadBytes: 0,
  ReadHitBytes: 0,
  WriteReq: 0,
  WriteBytes: 0,
  WriteCached: 0,
  WbFlush: 0,
  WbBytes: 0,
  EvictBytes: 0,
  CurBytes: 0,
  DirtyBytes: 0,
  ChunkCount: 0,
  InstanceCount: 0,
  CacheSizeMB: 0,
  EffectiveCacheMB: 0,
  WriteBackMode: 0,
  Enabled: 1,
  SafeMode: 0,
  RmwReads: 0,
  TrimCount: 0,
  IdleReclaimBytes: 0,
  LostDirtyBytes: 0,
  StripeRead: new Array<number>(64).fill(0),
  StripeWrite: new Array<number>(64).fill(0),
  StripeCount: 64,
  PressureLevel: 0,
  DynamicLimitMB: 0,
  AvailablePhysMB: 0,
  PeakBytes: 0,
  ReadaheadBytes: 0,
  ReadaheadHitBytes: 0,
  PressureShrinkBytes: 0,
  ReadaheadActive: 0,
  PanicActive: 0,
  BootFails: 0,
  DirtySnapshotMB: 0,
  CacheReadLatencyUs: 0,
  DiskReadLatencyUs: 0,
  CacheReadLatP50Us: 0,
  CacheReadLatP95Us: 0,
  CacheReadLatP99Us: 0,
  DiskReadLatP50Us: 0,
  DiskReadLatP95Us: 0,
  DiskReadLatP99Us: 0,
  EngineBlockSize: 0,
  GeometryRebuildCount: 0,
  GeometryRebuildLastStatus: 0,
  GeometryRebuildInProgress: 0,
  LastGeometryRebuildUtc: 0,
};

const MB = 1024 * 1024;

describe('hitRate 口径', () => {
  it('以字节为准；无读流量返回 null（不返回 0 假值）', () => {
    expect(hitRateBytes(ZERO)).toBeNull();
    expect(hitRateBytes({ ...ZERO, ReadBytes: 1000, ReadHitBytes: 422 })).toBeCloseTo(42.2);
  });

  it('次数命中率单独可算，且与字节口径可以不等', () => {
    const s: RbStats = { ...ZERO, ReadReq: 1000, ReadHit: 478, ReadBytes: 1000, ReadHitBytes: 422 };
    expect(hitRateCount(s)).toBeCloseTo(47.8);
    expect(hitRateBytes(s)).toBeCloseTo(42.2);
  });
});

describe('deriveRunState 分支', () => {
  it('熔断优先于一切：即使数据完好也报 danger', () => {
    const s: RbStats = {
      ...ZERO,
      PanicActive: 1,
      ReadBytes: 10 * MB,
      ReadHitBytes: 5 * MB,
      CurBytes: MB,
    };
    const r = deriveRunState({ stats: s, mountedVolumes: 2, totalVolumes: 4 });
    expect(r.tone).toBe('danger');
    expect(r.headline).toContain('全局熔断');
    expect(r.zeroBenefit).toBe(true);
  });

  it('安全模式只说写路径，不说"全部旁路"（读缓存仍然有效）', () => {
    const r = deriveRunState({ stats: { ...ZERO, SafeMode: 1 }, mountedVolumes: 1, totalVolumes: 2 });
    expect(r.tone).toBe('warn');
    expect(r.headline).toContain('写路径强制直写');
    expect(r.headline).not.toContain('旁路');
  });

  it('总开关关闭 = 全局旁路，且明确"是配置结果不是故障"', () => {
    const r = deriveRunState({ stats: { ...ZERO, Enabled: 0 }, mountedVolumes: 0, totalVolumes: 3 });
    expect(r.tone).toBe('warn');
    expect(r.headline).toContain('总开关已关闭');
    expect(r.detail).toContain('配置结果');
    expect(r.zeroBenefit).toBe(true);
  });

  it('开着但没卷：收益为零，并给出下一步动作', () => {
    const r = deriveRunState({ stats: ZERO, mountedVolumes: 0, totalVolumes: 4 });
    expect(r.tone).toBe('warn');
    expect(r.headline).toContain('没有卷被接管');
    expect(r.detail).toContain('加速');
    expect(r.zeroBenefit).toBe(true);
  });

  it('已接管但无读流量：0 不等于失效', () => {
    const r = deriveRunState({ stats: ZERO, mountedVolumes: 1, totalVolumes: 1 });
    expect(r.tone).toBe('neutral');
    expect(r.headline).toContain('还没有读流量');
    expect(r.detail).toContain('不等于失效');
  });

  it('本机实测组合：命中计数 >0 但占用/回写为 0 ⇒ 必须说"没有收益"', () => {
    const s: RbStats = {
      ...ZERO,
      ReadReq: 9000,
      ReadHit: 4300, // 47.78%
      ReadBytes: 900 * MB,
      ReadHitBytes: 380 * MB, // 42.22%
      CurBytes: 0,
      WbBytes: 0,
      EffectiveCacheMB: 0,
    };
    const r = deriveRunState({ stats: s, mountedVolumes: 1, totalVolumes: 1 });
    expect(r.tone).toBe('warn');
    expect(r.zeroBenefit).toBe(true);
    expect(r.headline).toContain('没有吸收任何数据');
    expect(r.headline).not.toContain('加速中');
    expect(r.detail).toContain('历史累计');
    expect(r.detail).toContain('42.22%');
  });

  it('正常服务：结论句里的数字来自 stats', () => {
    const s: RbStats = {
      ...ZERO,
      ReadReq: 1000,
      ReadHit: 500,
      ReadBytes: 100 * MB,
      ReadHitBytes: 60 * MB,
      CurBytes: 40 * MB,
      WbBytes: 3 * MB,
      DirtyBytes: 1 * MB,
    };
    const r = deriveRunState({ stats: s, mountedVolumes: 2, totalVolumes: 4 });
    expect(r.tone).toBe('ok');
    expect(r.zeroBenefit).toBe(false);
    expect(r.headline).toContain('2 个卷');
    expect(r.headline).toContain('40.0 MB');
    expect(r.headline).toContain('60.0 MB');
    expect(r.detail).toContain('60.00%');
  });
});

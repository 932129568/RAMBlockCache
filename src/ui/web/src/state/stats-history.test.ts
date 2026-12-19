import { afterEach, describe, expect, it, beforeEach, vi } from 'vitest';
import { endStatsSession, getStatsHistory, hasReadTraffic, recordStatsSample } from './stats-history';
import type { RbStats } from '@protocol/types';

/** 统计差值语义回归（WS-RACE 级：计数器回退不得产生负值/假值） */
function mkStats(over: Partial<RbStats>): RbStats {
  return {
    ReadReq: 0, ReadHit: 0, ReadBytes: 0, ReadHitBytes: 0, WriteReq: 0, WriteBytes: 0,
    WriteCached: 0, WbFlush: 0, WbBytes: 0, EvictBytes: 0, CurBytes: 0, DirtyBytes: 0,
    ChunkCount: 0, InstanceCount: 0, CacheSizeMB: 0, EffectiveCacheMB: 0, WriteBackMode: 0,
    Enabled: 0, SafeMode: 0, RmwReads: 0, TrimCount: 0, IdleReclaimBytes: 0, LostDirtyBytes: 0,
    StripeRead: new Array(64).fill(0), StripeWrite: new Array(64).fill(0),
    StripeCount: 0, PressureLevel: 0, DynamicLimitMB: 0, AvailablePhysMB: 0, PeakBytes: 0,
    ReadaheadBytes: 0, ReadaheadHitBytes: 0, PressureShrinkBytes: 0, ReadaheadActive: 0,
    PanicActive: 0, BootFails: 0, DirtySnapshotMB: 0, CacheReadLatencyUs: 0, DiskReadLatencyUs: 0,
    // [U1 2026-11-06] RB_STATS 末尾纯追加：夹具补齐分位字段（0=尚无样本）
    CacheReadLatP50Us: 0, CacheReadLatP95Us: 0, CacheReadLatP99Us: 0,
    DiskReadLatP50Us: 0, DiskReadLatP95Us: 0, DiskReadLatP99Us: 0,
    // [83 2026-11-07] RB_STATS 末尾纯追加：几何重建五字段夹具补齐
    EngineBlockSize: 0, GeometryRebuildCount: 0, GeometryRebuildLastStatus: 0,
    GeometryRebuildInProgress: 0, LastGeometryRebuildUtc: 0,
    ...over,
  };
}

describe('stats-history 差值语义', () => {
  let now = Date.now();
  beforeEach(() => {
    now += 120_000; // Expire the previous test's ring on the first sample.
    // Ensure every consecutive sample exercises the actual delta calculation.
    vi.spyOn(Date, 'now').mockImplementation(() => (now += 1000));
  });
  afterEach(() => { vi.restoreAllMocks(); });

  it('uses bridge sample time across uneven delivery, never across a bridge restart', () => {
    const mib = 1024 * 1024;
    endStatsSession();
    vi.mocked(Date.now).mockReturnValueOnce(1000).mockReturnValueOnce(1375).mockReturnValueOnce(2000);
    recordStatsSample(mkStats({ BridgeClockId: 'a', BridgeSampleUs: 0 }));
    recordStatsSample(mkStats({ BridgeClockId: 'a', BridgeSampleUs: 250000,
      ReadBytes: 8 * mib, ReadHitBytes: 4 * mib, WriteBytes: 4 * mib, StripeRead: [mib] }));
    const latest = getStatsHistory().at(-1)!;
    expect(latest).toMatchObject({ intervalMs: 250, hitMBps: 16, diskMBps: 16, writeMBps: 16, hitRate: 50 });
    expect(latest.stripeRate[0]).toBe(4);
    recordStatsSample(mkStats({ BridgeClockId: 'b', BridgeSampleUs: 500000, ReadBytes: 10 * mib }));
    expect(getStatsHistory()).toHaveLength(1);
    expect(getStatsHistory()[0]?.intervalMs).toBeNull();
    endStatsSession();
  });

  it('uses actual elapsed time for both initial and steady readings, and resets between sessions', () => {
    const mib = 1024 * 1024;
    const baseline = mkStats({ ReadBytes: 0, ReadHitBytes: 0 });
    endStatsSession();
    vi.mocked(Date.now).mockReturnValueOnce(10000).mockReturnValueOnce(10250).mockReturnValueOnce(11250);
    recordStatsSample(baseline);
    recordStatsSample({ ...baseline, ReadBytes: 2 * mib, ReadHitBytes: mib, WriteBytes: mib });
    recordStatsSample({ ...baseline, ReadBytes: 10 * mib, ReadHitBytes: 5 * mib, WriteBytes: 5 * mib });
    const samples = getStatsHistory();
    expect(samples.map(s => s.intervalMs)).toEqual([null, 250, 1000]);
    for (const s of samples.slice(1)) {
      expect(s).toMatchObject({ hitRate: 50, hitMBps: 4, diskMBps: 4, writeMBps: 4 });
    }
    vi.mocked(Date.now).mockReturnValueOnce(10999);
    recordStatsSample(baseline);
    expect(getStatsHistory()).toHaveLength(1);
    expect(getStatsHistory()[0]?.intervalMs).toBeNull();
    endStatsSession();
    expect(getStatsHistory()).toHaveLength(0);
  });

  it('首个采样无差值（不画假吞吐）', () => {
    recordStatsSample(mkStats({ ReadBytes: 1000, ReadHitBytes: 500 }));
    const h = getStatsHistory();
    const last = h[h.length - 1]!;
    expect(h).toHaveLength(1);
    expect(last.hitMBps).toBe(0);
    expect(last.diskMBps).toBe(0);
    expect(last.hitRate).toBeNull();
  });

  it('计数器回退（驱动重启）记 0 不记负', () => {
    recordStatsSample(mkStats({ ReadBytes: 10_000_000, ReadHitBytes: 5_000_000 }));
    const before = getStatsHistory().length;
    // 回退：ReadHitBytes 比上一采样更小
    recordStatsSample(mkStats({ ReadBytes: 10_000_001, ReadHitBytes: 1 }));
    const last = getStatsHistory()[getStatsHistory().length - 1]!;
    expect(getStatsHistory().length).toBe(before + 1);
    expect(last.hitMBps).toBe(0);
    /* [FIX 2026-11-13] 旧断言只要求 >=0，掩盖了「重启被画成正向尖峰」的缺陷：
     * 派生差值 5,000,000 → 10,000,000 满足 cur>=old，被当真流量。
     * 契约是「该周期差值记 0」，所以这里必须严格等于 0。 */
    expect(last.diskMBps).toBe(0);
  });

  it('驱动重启只回退 ReadBytes 时不得产生下盘假吞吐', () => {
    // 建立基线：全命中，下盘读为 0
    recordStatsSample(mkStats({ ReadBytes: 8_000_000, ReadHitBytes: 8_000_000, WriteBytes: 1_000 }));
    recordStatsSample(mkStats({ ReadBytes: 9_000_000, ReadHitBytes: 9_000_000, WriteBytes: 2_000 }));
    // 重启：ReadBytes 归零后只涨了一点点，ReadHitBytes 同步归零
    recordStatsSample(mkStats({ ReadBytes: 1_000, ReadHitBytes: 0, WriteBytes: 10 }));
    const last = getStatsHistory()[getStatsHistory().length - 1]!;
    expect(last.diskMBps).toBe(0);
    expect(last.hitMBps).toBe(0);
    expect(last.writeMBps).toBe(0);
  });

  it('跨过两分钟窗口时重新建立基线，下一次读取才算流量', () => {
    now += 120_000;
    recordStatsSample(mkStats({ ReadBytes: 1_000_000, ReadHitBytes: 250_000 }));
    expect(getStatsHistory()).toHaveLength(1);
    expect(hasReadTraffic()).toBe(false);
    recordStatsSample(mkStats({ ReadBytes: 2_000_000, ReadHitBytes: 1_000_000 }));
    expect(hasReadTraffic()).toBe(true);
  });

  it('趋势按相邻采样的命中字节占比计算，空闲周期断线', () => {
    recordStatsSample(mkStats({ ReadBytes: 4_000_000, ReadHitBytes: 2_000_000 }));
    recordStatsSample(mkStats({ ReadBytes: 8_000_000, ReadHitBytes: 3_000_000 }));
    const last = getStatsHistory()[getStatsHistory().length - 1]!;
    expect(last.hitRate).toBeCloseTo(25, 5);
    recordStatsSample(mkStats({ ReadBytes: 8_000_000, ReadHitBytes: 3_000_000 }));
    expect(getStatsHistory().at(-1)?.hitRate).toBeNull();
  });

  it('读计数回退时抑制其他计数器的假增量', () => {
    recordStatsSample(mkStats({ ReadBytes: 5000, ReadHitBytes: 10 }));
    recordStatsSample(mkStats({ ReadBytes: 2000, ReadHitBytes: 20, StripeRead: [1024], WriteBytes: 512 }));
    const latest = getStatsHistory().at(-1)!;
    expect(latest).toMatchObject({ hitRate: null, hitMBps: 0, diskMBps: 0, writeMBps: 0 });
    expect(latest.stripeRate[0]).toBe(0);
  });

  it('命中字节增量超过读增量时不显示无效的命中率', () => {
    recordStatsSample(mkStats({ ReadBytes: 900, ReadHitBytes: 200 }));
    recordStatsSample(mkStats({ ReadBytes: 1000, ReadHitBytes: 500 }));
    expect(getStatsHistory().at(-1)?.hitRate).toBeNull();
  });
});

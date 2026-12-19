/**
 * 统计采样历史 —— 收益页的序列数据源。
 *
 * 采样由 App 级唯一轮询器（StatsPoller，1s）推入；本模块只做差值换算与环形存储。
 * 差值口径与 WPF MainViewModel.SampleStripeHeat 一致：累计计数器取相邻采样差，
 * 计数器回退（驱动重启）视为清零重建，该周期差值记 0，绝不画负值/假值。
 */

import type { RbStats } from '@protocol/types';

export interface StatsSample {
  /** 采样时刻（本地毫秒） */
  t: number;
  /** Elapsed time between valid snapshots, absent for a new baseline or a reset. */
  intervalMs: number | null;
  /** 采样区间内字节命中率 %，无有效读差值时断线 */
  hitRate: number | null;
  /** 命中读 MB/s（本采样周期差值） */
  hitMBps: number;
  /** 下盘读 MB/s（ReadBytes - ReadHitBytes 的周期差值） */
  diskMBps: number;
  /** 命中读延迟 EWMA µs（0=未采样，透传） */
  cacheLatUs: number;
  /** 下盘读延迟 EWMA µs（0=未采样，透传） */
  diskLatUs: number;
  /** 64 分片读速率 MB/s（StripeRead 差值；热力图消费） */
  stripeRate: number[];
  /** 总写吞吐 MB/s（WriteBytes 差值；直写模式下≈磁盘写，回写=进缓存速度） */
  writeMBps: number;
  /** 进缓存写 MB/s（WriteCached 差值；直写模式=0 是诚实值不是缺陷） */
  cachedWriteMBps: number;
  /** 64 分片写速率 MB/s（StripeWrite 差值；WPF StripeHeat 写侧对称面） */
  stripeWriteRate: number[];
}

const RING_MAX = 120; // 1s × 120 = 2 分钟窗口
const WINDOW_MS = 120_000;
const ring: StatsSample[] = [];
let prev: { t: number; stats: RbStats } | null = null;

const MB = 1024 * 1024;

function sampleIntervalMs(previous: RbStats, current: RbStats, fallbackMs: number): number | null {
  const a = previous.BridgeSampleUs;
  const b = current.BridgeSampleUs;
  if (a === undefined && b === undefined &&
      previous.BridgeClockId === undefined && current.BridgeClockId === undefined) return fallbackMs;
  // Never compare timestamps across bridge restarts or across clock sources.
  if (typeof current.BridgeClockId !== 'string' || !current.BridgeClockId ||
      previous.BridgeClockId !== current.BridgeClockId ||
      typeof a !== 'number' || typeof b !== 'number' ||
      !Number.isSafeInteger(a) || !Number.isSafeInteger(b) || a < 0 || b <= a) return null;
  return (b - a) / 1000;
}

export function endStatsSession() {
  prev = null;
  ring.length = 0;
}

export function recordStatsSample(stats: RbStats): void {
  const now = Date.now();
  if (prev && now < prev.t) endStatsSession();
  const sample: StatsSample = {
    t: now,
    intervalMs: null,
    hitRate: null,
    hitMBps: 0,
    diskMBps: 0,
    cacheLatUs: stats.CacheReadLatencyUs,
    diskLatUs: stats.DiskReadLatencyUs,
    stripeRate: new Array<number>(64).fill(0),
    writeMBps: 0,
    cachedWriteMBps: 0,
    stripeWriteRate: new Array<number>(64).fill(0),
  };

  // Background throttling and reconnects can leave much older samples in the ring.
  while (ring.length && now - ring[0]!.t >= WINDOW_MS) ring.shift();
  if (prev && now - prev.t < WINDOW_MS) {
    const elapsed = sampleIntervalMs(prev.stats, stats, now - prev.t);
    if (elapsed === null || elapsed >= WINDOW_MS) {
      endStatsSession();
    } else if (elapsed > 50) {
      /* [FIX 2026-11-13] 回退检测必须在**原始计数器**上做，不能对派生差值做。
       * 旧实现用 `ReadBytes - ReadHitBytes` 的差值比较：驱动重启后
       * ReadBytes 归零再涨、ReadHitBytes 归零，两个派生差值可能满足
       * `cur >= old`，于是一次重启被画成一个正向吞吐尖峰
       * （例：prev 10,000,000/5,000,000 → 重启后 10,000,001/1，
       *  派生差值 5,000,000 → 10,000,000，被当成 +4.77 MB/s 的真实流量）。
       * 现改为：任一原始计数器回退 ⇒ 本次采样整体视为重建，全部记 0。 */
      const old = prev.stats;
      const read = stats.ReadBytes - old.ReadBytes;
      const hit = stats.ReadHitBytes - old.ReadHitBytes;
      const write = stats.WriteBytes - old.WriteBytes;
      const cached = stats.WriteCached - old.WriteCached;
      const scale = 1000 / (elapsed * MB);
      if (read >= 0 && hit >= 0 && write >= 0 && cached >= 0) {
        sample.intervalMs = elapsed;
        // Counters are sampled independently. A hit delta larger than the read
        // delta cannot describe a complete interval.
        if (read > 0 && hit <= read) {
          sample.hitRate = (hit / read) * 100;
          sample.hitMBps = hit * scale;
          sample.diskMBps = (read - hit) * scale;
        }
        sample.writeMBps = write * scale;
        sample.cachedWriteMBps = cached * scale;
        for (let i = 0; i < 64; i++) {
          sample.stripeRate[i] = Math.max(0, (stats.StripeRead[i] ?? 0) - (old.StripeRead[i] ?? 0)) * scale;
          sample.stripeWriteRate[i] = Math.max(0, (stats.StripeWrite[i] ?? 0) - (old.StripeWrite[i] ?? 0)) * scale;
        }
      }
    }
  }
  prev = { t: now, stats };

  ring.push(sample);
  if (ring.length > RING_MAX) ring.shift();
}

/** 只读快照：调用方拿到副本，渲染期遍历安全 */
export function getStatsHistory(): StatsSample[] {
  return ring.slice();
}

/** 是否出现过真实读流量（决定收益页画图还是显式空态） */
export function hasReadTraffic(): boolean {
  return ring.some((s) => s.hitRate !== null || s.hitMBps > 0 || s.diskMBps > 0);
}

/** 是否出现过真实写流量（写吞吐图空态判定） */
export function hasWriteTraffic(): boolean {
  return ring.some((s) => s.writeMBps > 0 || s.cachedWriteMBps > 0);
}

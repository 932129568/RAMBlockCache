// src/ui/web/src/features/benefit/benefit-facts.test.ts
//
// 收益页四种形态的措辞契约。
//
// 最要命的一种是把「没取到」写成「收益为 0」：读者会据此判断"缓存没用"，
// 而真实情况可能只是桥接没连上。四条分支各钉一句必须出现、一句必须不出现。

import { describe, expect, it } from 'vitest';
import type { RbStats } from '@protocol/types';
import { deriveBenefitVerdict, hitRatePct } from './benefit-facts';

function stats(patch: Partial<RbStats>): RbStats {
  return {
    ReadBytes: 0,
    ReadHitBytes: 0,
    ReadHit: 0,
    ReadReq: 0,
    ...patch,
  } as unknown as RbStats;
}

describe('hitRatePct', () => {
  it('0 分母返回 null，而不是 0%', () => {
    expect(hitRatePct(undefined)).toBeNull();
    expect(hitRatePct(stats({ ReadBytes: 0 }))).toBeNull();
  });

  it('按字节计算', () => {
    expect(hitRatePct(stats({ ReadBytes: 1000, ReadHitBytes: 250 }))).toBeCloseTo(25, 5);
  });
});

describe('deriveBenefitVerdict', () => {
  it('没取到统计 ≠ 收益为 0', () => {
    const v = deriveBenefitVerdict(undefined);
    expect(v.tone).toBe('neutral');
    expect(v.headline).toContain('还不知道');
    expect(v.headline).toContain('不是「收益为 0」');
    expect(v.badge).toBe('尚未取到统计');
  });

  it('有统计但零读流量：说没有 I/O，不说零命中', () => {
    const v = deriveBenefitVerdict(stats({}));
    expect(v.badge).toBe('尚无读流量');
    expect(v.headline).toContain('还没有读 I/O');
  });

  it('有读流量但零命中：必须直说没省下任何字节，且不给收益结论', () => {
    const v = deriveBenefitVerdict(stats({ ReadBytes: 100 * 1024 * 1024, ReadHit: 0 }));
    expect(v.tone).toBe('warn');
    expect(v.badge).toBe('零命中');
    expect(v.headline).toContain('一笔读都没有命中');
    expect(v.headline).not.toContain('寻道');
    expect(v.detail).toContain('不是收益');
  });

  it('有命中才给收益结论，且口径是字节', () => {
    const v = deriveBenefitVerdict(
      stats({ ReadBytes: 200 * 1024 * 1024, ReadHitBytes: 100 * 1024 * 1024, ReadHit: 1234 }),
    );
    expect(v.tone).toBe('ok');
    expect(v.badge).toBe('有真实收益');
    expect(v.headline).toContain('100.0 MB');
    expect(v.detail).toContain('1,234');
    expect(v.detail).toContain('按命中字节统计');
    expect(v.detail).not.toContain('寻道');
  });
});

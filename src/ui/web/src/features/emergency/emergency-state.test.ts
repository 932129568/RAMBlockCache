// src/ui/web/src/features/emergency/emergency-state.test.ts
//
// 应急页状态判定的诚实性契约。
//
// 这一页最容易犯的错是「把没取到显示成正常」——旧实现就是这么写的：
// stats 为 undefined 时 panicking/safeMode 都是 false，页面直接输出
// 「当前运行正常，缓存按配置生效中」。读者在故障时刻打开这一页，看到的却是
// 一句凭空生成的"正常"。本文件把三条判断钉住：未知、熔断、安全模式。

import { describe, expect, it } from 'vitest';
import type { RbStats } from '@protocol/types';
import { deriveEmergencyState } from './emergency-state';

function stats(patch: Partial<RbStats>): RbStats {
  return { PanicActive: 0, SafeMode: 0, ...patch } as unknown as RbStats;
}

describe('deriveEmergencyState', () => {
  it('没有统计 = 未知，绝不表述为正常', () => {
    const s = deriveEmergencyState(undefined);
    expect(s.unknown).toBe(true);
    expect(s.tone).toBe('neutral');
    expect(s.recommended).toBeNull();
    expect(s.headline).toContain('尚未取到统计');
    expect(s.headline).not.toContain('正常');
    expect(s.detail).not.toContain('运行正常');
  });

  it('熔断中 → warn，建议动作是解除熔断', () => {
    const s = deriveEmergencyState(stats({ PanicActive: 1 }));
    expect(s.unknown).toBe(false);
    expect(s.tone).toBe('warn');
    expect(s.badge).toBe('熔断中');
    expect(s.recommended).toBe('panicClear');
    expect(s.headline).toContain('所有 I/O 已直通磁盘');
  });

  it('安全模式 → danger，建议动作是退出安全模式', () => {
    const s = deriveEmergencyState(stats({ SafeMode: 1 }));
    expect(s.tone).toBe('danger');
    expect(s.badge).toBe('安全模式');
    expect(s.recommended).toBe('exitSafeMode');
  });

  it('两者同时生效时两个都说，不合并成一个「异常」', () => {
    const s = deriveEmergencyState(stats({ PanicActive: 1, SafeMode: 1 }));
    expect(s.badge).toContain('熔断');
    expect(s.badge).toContain('安全模式');
    expect(s.detail).toContain('互不替代');
    expect(s.recommended).toBe('panicClear');
  });

  it('未熔断未进安全模式时只说这两件事，不替状态页下「缓存已接管」的结论', () => {
    const s = deriveEmergencyState(stats({}));
    expect(s.tone).toBe('ok');
    expect(s.recommended).toBeNull();
    expect(s.headline).toContain('未熔断');
    expect(s.detail).toContain('以「状态」页为准');
  });
});

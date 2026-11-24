// src/ui/web/src/features/diagnostics/diagnostics-facts.test.ts
//
// 诊断页结论口径的契约。
//
// 这里的判据全部沿用原实现（失败 > 超 SLO > 单次偏慢 > 正常未调用），
// 本文件的作用是**防止重构时偷偷改口径**：四种优先级各钉一条，外加
// 「未调用必须显式说出」这条防误读纪律。

import { describe, expect, it } from 'vitest';
import type { ChannelView } from '@state/trace-store';
import { deriveDiagnosticVerdict, statusOf } from './diagnostics-facts';

function ch(patch: Partial<ChannelView>): ChannelView {
  return {
    method: 0,
    name: '统计',
    state: 0,
    lastMs: null,
    calls: 0,
    failures: 0,
    p50: null,
    p95: null,
    slo: 'stats',
    sloBreached: false,
    ...patch,
  };
}

describe('deriveDiagnosticVerdict', () => {
  it('没有样本：明说「还没问到」，不说「正常」', () => {
    const v = deriveDiagnosticVerdict([ch({}), ch({})], 0);
    expect(v.tone).toBe('neutral');
    expect(v.badge).toBe('尚无样本');
    expect(v.text).toContain('还没问到');
    expect(v.text).toContain('不是「问坏了」');
    expect(v.called).toBe(0);
  });

  it('失败优先于超 SLO：危险色 + 点名通道', () => {
    const v = deriveDiagnosticVerdict(
      [ch({ name: '命令', state: 3 }), ch({ name: '统计', state: 1, sloBreached: true })],
      0,
    );
    expect(v.tone).toBe('danger');
    expect(v.badge).toBe('1 通道失败');
    expect(v.text).toContain('命令');
    expect(v.failed).toBe(1);
    expect(v.breached).toBe(1);
  });

  it('无失败但超 SLO：警告色，且明确「功能可用但在变慢」', () => {
    const v = deriveDiagnosticVerdict([ch({ state: 1, sloBreached: true })], 0);
    expect(v.tone).toBe('warn');
    expect(v.text).toContain('在变慢');
  });

  it('无失败无超 SLO 但有偏慢样本：仍给警告，点名 ≥50ms', () => {
    const v = deriveDiagnosticVerdict([ch({ state: 2 })], 0);
    expect(v.tone).toBe('warn');
    expect(v.text).toContain('≥50ms');
  });

  it('全正常：绿色且说明「全部未超 SLO」', () => {
    const v = deriveDiagnosticVerdict([ch({ state: 1 })], 0);
    expect(v.tone).toBe('ok');
    expect(v.badge).toBe('通道正常');
    expect(v.text).toContain('全部正常且未超 SLO');
    expect(v.text).not.toContain('ERROR');
  });

  it('ERROR 日志条数追加在结论里，不覆盖原结论', () => {
    const v = deriveDiagnosticVerdict([ch({ state: 1 })], 3);
    expect(v.text).toContain('全部正常且未超 SLO');
    expect(v.text).toContain('3 条 ERROR');
  });
});

describe('statusOf（NTSTATUS 双轨）', () => {
  it('0 与 0xFFFFFFFF 不带状态，不显示', () => {
    expect(statusOf(0)).toBeNull();
    expect(statusOf(0xffffffff)).toBeNull();
  });

  it('0xC0000000 段是真错误', () => {
    expect(statusOf(0xc0000001)?.error).toBe(true);
  });

  /* [2026-11-22] 边界回归：判红那一步曾写成 `(u & 0xC0000000) === 0xC0000000`，
   * JS 位运算结果是有符号 32 位 —— 左式得 -1073741824，永不等于 3221225472，
   * 于是真错误码从未被标红过（与注释不符）。下面三档把边界钉死：
   * 0xBFFFFFFF 是「最高位段的分界前一格」，必须仍判非错误，
   * 才能证明 `>= 0xC0000000` 不是靠「高位段全红」蒙对的。 */
  it('判红边界：0xBFFFFFFF 非错误 / 0xC0000000 起为错误', () => {
    expect(statusOf(0xbfffffff)?.error).toBe(false);
    expect(statusOf(0xc0000000)?.error).toBe(true);
    expect(statusOf(0xffffffff)).toBeNull(); /* 0xFFFFFFFF 先被哨兵拦下 */
  });

  it('0x80000000 段（warning）不标红', () => {
    expect(statusOf(0x80000000)?.error).toBe(false);
  });

  it('小整数等非错误码：显示但不标红', () => {
    const s = statusOf(5);
    expect(s?.text).toBe('0x5');
    expect(s?.error).toBe(false);
  });
});
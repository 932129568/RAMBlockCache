// @vitest-environment jsdom
// src/ui/web/src/features/emergency/EmergencyPage.layout.test.tsx
//
// 应急页的三条硬红线，做成可执行断言：
//   ① 一步直达：四个动作按钮没有入场延迟（无 stagger / 无动画类），顺序恒定；
//   ② 不包装判据：没有统计时页面不得出现「正常运行」，且只认 PanicActive/SafeMode；
//   ③ 不隐藏失败：动作失败（含抛异常）必须在页面内留痕，不能只闪一个 toast。

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import type { ReactNode } from 'react';
import type { RbStats } from '@protocol/types';
import EmergencyPage from './EmergencyPage';
import { useDriverStore } from '@state/driver-store';

const { confirmMock, toastMock } = vi.hoisted(() => ({
  confirmMock: vi.fn(async () => true),
  toastMock: vi.fn(),
}));

vi.mock('@state/confirm-store', () => ({ confirmDialog: () => confirmMock() }));
vi.mock('@state/toast-store', () => ({ toast: (...args: unknown[]) => toastMock(...args) }));

function makeStats(patch: Partial<RbStats>): RbStats {
  return {
    PanicActive: 0,
    SafeMode: 0,
    BootFails: 0,
    DirtySnapshotMB: 0,
    LostDirtyBytes: 0,
    ...patch,
  } as unknown as RbStats;
}

function setTransport(overrides: Record<string, unknown>): void {
  useDriverStore.setState({
    phase: 'online',
    transport: overrides as unknown as ReturnType<typeof useDriverStore.getState>['transport'],
  });
}

function renderPage(stats?: RbStats) {
  const qc = new QueryClient({
    defaultOptions: { queries: { retry: false, queryFn: () => Promise.reject(new Error('不应被调用')) } },
  });
  if (stats) qc.setQueryData(['rb', 'stats'], stats);
  const Wrapper = ({ children }: { children: ReactNode }) => (
    <QueryClientProvider client={qc}>{children}</QueryClientProvider>
  );
  return render(<EmergencyPage />, { wrapper: Wrapper });
}

beforeEach(() => {
  confirmMock.mockReset();
  confirmMock.mockResolvedValue(true);
  toastMock.mockReset();
  setTransport({
    panic: async () => ({ ok: true, value: undefined }),
    panicClear: async () => ({ ok: true, value: undefined }),
    flush: async () => ({ ok: true, value: undefined }),
    exitSafeMode: async () => ({ ok: true, value: undefined }),
  });
});

afterEach(() => {
  cleanup();
});

describe('EmergencyPage 救援路径', () => {
  it('四个动作顺序恒定，且没有任何入场延迟/动画类', () => {
    renderPage(makeStats({}));
    const buttons = Array.from(document.querySelectorAll('[data-action]'));
    expect(buttons.map((b) => b.getAttribute('data-action'))).toEqual([
      'panic',
      'panicClear',
      'flush',
      'exitSafeMode',
    ]);
    for (const b of buttons) {
      const el = b as HTMLElement;
      // stagger 阶梯延迟是"为了视觉效果加的等待"，在救援页不允许
      expect(el.style.animationDelay).toBe('');
      expect(el.className).not.toContain('rbc-fade-up');
    }
  });

  it('没有统计时不显示「正常」，而是明写状态未知', () => {
    renderPage(undefined);
    const hero = screen.getByTestId('emergency-hero');
    expect(hero.getAttribute('data-emergency-unknown')).toBe('true');
    expect(hero.textContent ?? '').toContain('尚未取到统计');
    expect(document.body.textContent ?? '').not.toContain('当前运行正常');
  });

  it('熔断中：徽标与建议动作对齐，但不重排按钮（防误触）', () => {
    renderPage(makeStats({ PanicActive: 1 }));
    expect(screen.getByTestId('emergency-hero').textContent ?? '').toContain('全局熔断中');
    const recommended = document.querySelector('[data-recommended="true"]');
    expect(recommended?.getAttribute('data-action')).toBe('panicClear');
    // 顺序仍然是固定的那一套
    expect(Array.from(document.querySelectorAll('[data-action]')).map((b) => b.getAttribute('data-action'))).toEqual([
      'panic',
      'panicClear',
      'flush',
      'exitSafeMode',
    ]);
  });

  it('动作失败时页面内留下失败回执，原样显示原因', async () => {
    setTransport({
      panic: async () => ({ ok: false, error: { message: '驱动返回 STATUS_ACCESS_DENIED' } }),
    });
    renderPage(makeStats({}));
    fireEvent.click(document.querySelector('[data-action="panic"]')!);
    await waitFor(() => {
      const receipts = screen.getByTestId('emergency-receipts');
      expect(receipts.textContent ?? '').toContain('失败');
      expect(receipts.textContent ?? '').toContain('STATUS_ACCESS_DENIED');
    });
    expect(toastMock).toHaveBeenCalledWith('danger', expect.stringContaining('失败'), expect.any(String));
  });

  it('抛异常也算失败（不许 catch 掉），并保留「请求未完成」的原文', async () => {
    setTransport({
      flush: async () => {
        throw new Error('控制通道 30000ms 无响应');
      },
    });
    renderPage(makeStats({}));
    fireEvent.click(document.querySelector('[data-action="flush"]')!);
    await waitFor(() => {
      const receipts = screen.getByTestId('emergency-receipts');
      expect(receipts.textContent ?? '').toContain('请求未完成');
      expect(receipts.textContent ?? '').toContain('30000ms 无响应');
    });
  });

  it('成功时如实写「驱动已确认执行」，不写成「已下发」', async () => {
    renderPage(makeStats({}));
    fireEvent.click(document.querySelector('[data-action="panic"]')!);
    await waitFor(() => {
      const receipts = screen.getByTestId('emergency-receipts');
      expect(receipts.textContent ?? '').toContain('成功');
      expect(receipts.textContent ?? '').toContain('Status=0');
    });
  });

  it('取消确认框时不发命令、不留回执', async () => {
    confirmMock.mockResolvedValue(false);
    const panic = vi.fn(async () => ({ ok: true, value: undefined }));
    setTransport({ panic });
    renderPage(makeStats({}));
    fireEvent.click(document.querySelector('[data-action="panic"]')!);
    await waitFor(() => expect(confirmMock).toHaveBeenCalled());
    expect(panic).not.toHaveBeenCalled();
    expect(screen.getByTestId('emergency-receipts').textContent ?? '').toContain('还没有执行过');
  });

  it('故障面快照在无统计时显式占位，不渲染 0 值', () => {
    renderPage(undefined);
    const snap = screen.getByTestId('emergency-faultsnapshot');
    expect(snap.textContent ?? '').toContain('尚未取到统计');
    expect(snap.textContent ?? '').not.toContain('LostDirty');
  });
});

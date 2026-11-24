// @vitest-environment jsdom
// src/ui/web/src/components/GlobalAlertBanner.tier1.test.tsx
//
// 全局告警条的 Tier 1 契约（2026-11-21 唯一一处全局壳层改动）。
//
// 判据只两条，都是"结构"而不是"观感"：
//   ① 每条告警必须挂 `.rbc-tier-1` —— 它是悬浮指挥层，与页面内 Tier 2/3 不同层；
//   ② **不得**再自己写圆角（`rounded-*`）。Tier 1 的 bezel 是圆角的唯一来源，
//      两条规则抢同一条声明时谁赢取决于顺序，那是不可维护的。
//
// 另外钉住一条诚实性：告警的语义底色（danger/warning）必须保留，不许为了让
// 玻璃"看起来像玻璃"而换成中性渐变 —— 那是把判据包装成更好看。

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { cleanup, render } from '@testing-library/react';
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import { MemoryRouter } from 'react-router';
import type { ReactNode } from 'react';
import type { RbStats } from '@protocol/types';
import GlobalAlertBanner from './GlobalAlertBanner';
import { useDriverStore } from '@state/driver-store';

function stats(patch: Partial<RbStats>): RbStats {
  return {
    PanicActive: 0,
    SafeMode: 0,
    LostDirtyBytes: 0,
    BootFails: 0,
    ...patch,
  } as unknown as RbStats;
}

function setStats(patch: Partial<RbStats>): void {
  const value = stats(patch);
  useDriverStore.setState({
    phase: 'online',
    transport: {
      getStats: async () => ({ ok: true, value }),
    } as unknown as ReturnType<typeof useDriverStore.getState>['transport'],
  });
}

function renderBanner() {
  const qc = new QueryClient({ defaultOptions: { queries: { retry: false } } });
  const Wrapper = ({ children }: { children: ReactNode }) => (
    <QueryClientProvider client={qc}>
      <MemoryRouter>{children}</MemoryRouter>
    </QueryClientProvider>
  );
  return render(<GlobalAlertBanner />, { wrapper: Wrapper });
}

beforeEach(() => {
  setStats({ PanicActive: 1, LostDirtyBytes: 4096 });
});

afterEach(cleanup);

describe('GlobalAlertBanner 的 Tier 1 归属', () => {
  it('每条告警都挂 rbc-tier-1，且不再自己写圆角', async () => {
    renderBanner();
    const rows = await vi.waitFor(() => {
      const found = document.querySelectorAll('[data-testid="global-alert-row"]');
      expect(found.length).toBeGreaterThan(0);
      return Array.from(found);
    });
    for (const row of rows) {
      expect(row.className).toContain('rbc-tier-1');
      // 圆角只允许来自 Tier 1 的 bezel
      expect(row.className).not.toMatch(/(^|\s)rounded(-|\[)/);
    }
  });

  it('保留语义底色：危险态不许换成中性玻璃底', async () => {
    renderBanner();
    const row = await vi.waitFor(() => {
      const el = document.querySelector<HTMLElement>('[data-testid="global-alert-row"]');
      expect(el).toBeTruthy();
      return el!;
    });
    expect(row.style.background).toContain('--rbc-danger-bg');
  });

  it('正常态零 DOM（异常优先，但正常时不占版面）', async () => {
    cleanup();
    setStats({});
    renderBanner();
    // 首帧 data 尚未到达时同样不渲染，这里等一拍确认它稳定为空
    await Promise.resolve();
    expect(document.querySelectorAll('[data-testid="global-alert-row"]')).toHaveLength(0);
  });
});
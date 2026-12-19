// @vitest-environment jsdom
// src/ui/web/src/features/benefit/BenefitPage.layout.test.tsx
//
// 收益页版式与诚实性契约：
//   · 首屏是 5 + 7 的 12 栅格，左侧结论必须 Tier 2，右侧三块 KPI 必须 Tier 3；
//   · 吞吐细节收在 `<details>` 里且默认收起（首屏只放结论）；
//   · 零命中形态下不出现「省掉 N 次寻道」这种没有数据支撑的收益说法；
//   · 没有读流量时不初始化图表（不给读者看 0 曲线）。

import { afterEach, describe, expect, it, vi } from 'vitest';
import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import type { ReactNode } from 'react';
import type { RbStats } from '@protocol/types';
import BenefitPage from './BenefitPage';
import { recordStatsSample } from '@state/stats-history';

vi.mock('./BenefitChart', () => ({
  default: ({ label }: { label: string }) => <div role="img" aria-label={label} />,
}));

function makeStats(patch: Partial<RbStats>): RbStats {
  return {
    ReadBytes: 0,
    ReadHitBytes: 0,
    ReadHit: 0,
    ReadReq: 0,
    ...patch,
  } as unknown as RbStats;
}

function renderPage(stats?: RbStats) {
  const qc = new QueryClient({
    defaultOptions: { queries: { retry: false, queryFn: () => Promise.reject(new Error('不应被调用')) } },
  });
  if (stats) qc.setQueryData(['rb', 'stats'], stats);
  const Wrapper = ({ children }: { children: ReactNode }) => (
    <QueryClientProvider client={qc}>{children}</QueryClientProvider>
  );
  return render(<BenefitPage />, { wrapper: Wrapper });
}

afterEach(() => {
  cleanup();
  vi.restoreAllMocks();
});

describe('BenefitPage 版式', () => {
  it('首屏 5+7 栅格，Hero 是 Tier 2，三块 KPI 是 Tier 3', () => {
    renderPage(makeStats({ ReadBytes: 200 * 1024 * 1024, ReadHitBytes: 80 * 1024 * 1024, ReadHit: 700 }));
    const row = screen.getByTestId('benefit-hero-row');
    expect(row.className).toContain('lg:grid-cols-12');

    const hero = screen.getByTestId('benefit-hero');
    expect(hero.className).toContain('rbc-tier-2');
    expect(hero.className).toContain('lg:col-span-5');

    const kpis = screen.getAllByTestId('benefit-kpi');
    expect(kpis).toHaveLength(3);
    for (const k of kpis) {
      expect(k.className).toContain('rbc-tier-3');
      expect(k.className).not.toContain('rbc-card');
    }
  });

  it('吞吐细节默认收起，且不抢首屏', () => {
    renderPage(makeStats({ ReadBytes: 1000 }));
    const more = screen.getByTestId('benefit-more') as HTMLDetailsElement;
    expect(more.tagName).toBe('DETAILS');
    expect(more.open).toBe(false);
  });

  it('零命中：不出现「省掉 N 次寻道」的收益结论', () => {
    renderPage(makeStats({ ReadBytes: 300 * 1024 * 1024, ReadHit: 0 }));
    const hero = screen.getByTestId('benefit-hero');
    const text = hero.textContent ?? '';
    expect(text).toContain('一笔读都没有命中');
    expect(text).not.toContain('次读寻道');
    expect(document.body.textContent ?? '').not.toContain('加速中');
  });

  it('没有统计时主数字是「—」，并明写未知', () => {
    renderPage(undefined);
    const hero = screen.getByTestId('benefit-hero');
    expect(hero.textContent ?? '').toContain('—');
    expect(hero.textContent ?? '').toContain('还不知道');
  });

  it('没有读流量时不初始化任何图表', () => {
    renderPage(makeStats({ ReadBytes: 0 }));
    expect(document.querySelectorAll('[role="img"]')).toHaveLength(0);
  });

  it('纯写入只在展开时挂载写吞吐图，收起后释放画布', async () => {
    const now = vi.spyOn(Date, 'now').mockReturnValue(1000);
    const sample = makeStats({ StripeRead: [], StripeWrite: [], WriteBytes: 0, WriteCached: 0 });
    recordStatsSample(sample);
    now.mockReturnValue(2000);
    const active = { ...sample, StripeWrite: [4096], WriteBytes: 4096 };
    recordStatsSample(active);
    renderPage(active);
    expect(screen.getByTestId('benefit-heat').textContent).toContain('暂无分片读流量');
    expect(screen.getByTestId('benefit-more').querySelector('div')).toBeNull();
    fireEvent.click(screen.getByText(/更多趋势/));
    await screen.findByRole('img', { name: /写吞吐折线图/ });
    expect(screen.getAllByRole('img')).toHaveLength(1);
    fireEvent.click(screen.getByText(/更多趋势/));
    await waitFor(() => expect(screen.queryAllByRole('img', { hidden: true })).toHaveLength(0));
  });

  it('口径脚注仍在（字节口径 / 采样差值 / 计数器回退记 0）', () => {
    renderPage(makeStats({}));
    const caveat = screen.getByTestId('benefit-caveat').textContent ?? '';
    expect(caveat).toContain('字节');
    expect(caveat).toContain('1s 采样差值');
    expect(caveat).toContain('记 0 不记负');
  });
});

// @vitest-environment jsdom
// src/ui/web/src/features/diagnostics/DiagnosticsPage.layout.test.tsx
//
// 诊断页版式契约：
//   · 首屏是一块 Tier 2 叙事玻璃（结论 + 四计数 + 段内跳转），不是四个分散的卡；
//   · 正文四段（通道/事件/日志/落盘）各自 id 可跳转，且背板一律 Tier 3；
//   · L2 规则自检必须折叠 —— 它是规则参考，不是实时遥测；
//   · 没有样本时结论说「还没问到」，不得出现「全部正常」。

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { cleanup, render, screen, waitFor } from '@testing-library/react';
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import type { ReactNode } from 'react';
import DiagnosticsPage from './DiagnosticsPage';
import { useDriverStore } from '@state/driver-store';

function renderPage() {
  const qc = new QueryClient({
    defaultOptions: { queries: { retry: false, queryFn: () => Promise.reject(new Error('不应被调用')) } },
  });
  const Wrapper = ({ children }: { children: ReactNode }) => (
    <QueryClientProvider client={qc}>{children}</QueryClientProvider>
  );
  return render(<DiagnosticsPage />, { wrapper: Wrapper });
}

beforeEach(() => {
  // IoctlMatrix 用 ResizeObserver 量宽（既有实现），jsdom 没有 → 给个空壳，
  // 免得测试因为环境缺 API 而整页崩掉。
  vi.stubGlobal(
    'ResizeObserver',
    class {
      observe(): void {}
      unobserve(): void {}
      disconnect(): void {}
    },
  );
  useDriverStore.setState({
    phase: 'online',
    transport: {
      getEvents: async () => ({ ok: true, value: { Count: 0, Cursor: 0, Items: [] } }),
      getLog: async () => ({ ok: true, value: { Count: 0, Items: [] } }),
    } as unknown as ReturnType<typeof useDriverStore.getState>['transport'],
  });
  // 落盘查询走 fetch（既有实现，不改端点）
  globalThis.fetch = (async (input: RequestInfo | URL) => {
    const url = String(input);
    if (url.includes('/rb/logs/open')) {
      return { ok: true, status: 200, json: async () => ({ ok: true }) } as unknown as Response;
    }
    if (url.includes('/rb/logs')) {
      return {
        ok: true,
        status: 200,
        json: async () => ({ dir: 'C:\\ProgramData\\RAMBlockCache\\logs', exists: true, files: [] }),
      } as unknown as Response;
    }
    return { ok: true, status: 200, json: async () => ({}) } as unknown as Response;
  }) as typeof fetch;
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('DiagnosticsPage 版式', () => {
  it('首屏是 Tier 2 结论块，含四个计数与段内跳转', () => {
    renderPage();
    const hero = screen.getByTestId('diag-hero');
    expect(hero.className).toContain('rbc-tier-2');
    expect(screen.getByTestId('diag-counters').children).toHaveLength(4);
    const nav = screen.getByRole('navigation', { name: '诊断段内跳转' });
    expect(Array.from(nav.querySelectorAll('a')).map((a) => a.getAttribute('href'))).toEqual([
      '#diag-channels',
      '#diag-events',
      '#diag-log',
      '#diag-archive',
    ]);
  });

  it('正文四段各自可跳转，且背板一律 Tier 3', () => {
    renderPage();
    for (const id of ['diag-channels', 'diag-events', 'diag-log', 'diag-archive']) {
      const sec = document.getElementById(id);
      expect(sec).toBeTruthy();
      const backplate = screen.getByTestId(id);
      expect(backplate.className).toContain('rbc-tier-3');
      expect(backplate.className).not.toContain('rbc-card');
    }
  });

  it('L2 规则自检默认折叠（规则参考不抢真数据的版面）', () => {
    renderPage();
    const det = screen.getByTestId('diag-l2') as HTMLDetailsElement;
    expect(det.tagName).toBe('DETAILS');
    expect(det.open).toBe(false);
    expect(det.textContent ?? '').toContain('非实时遥测');
  });

  it('无样本时结论说「还没问到」，不冒充正常', () => {
    renderPage();
    const text = screen.getByTestId('diag-hero').textContent ?? '';
    expect(text).toContain('还没问到');
    expect(text).not.toContain('全部正常');
    expect(screen.getByText('尚无样本')).toBeTruthy();
  });

  it('日志与事件为空时各自给显式空态，不留白', async () => {
    renderPage();
    await waitFor(() => {
      expect(screen.getByTestId('diag-events').textContent ?? '').toContain('暂无事件');
    });
    expect(screen.getByTestId('diag-log').textContent ?? '').toContain('日志环为空');
  });
});
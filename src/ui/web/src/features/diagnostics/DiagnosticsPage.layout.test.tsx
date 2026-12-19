// @vitest-environment jsdom
// src/ui/web/src/features/diagnostics/DiagnosticsPage.layout.test.tsx
//
// 诊断页版式契约：
//   · 首屏是一块 Tier 2 叙事玻璃（结论 + 四计数 + 段内跳转），不是四个分散的卡；
//   · 正文四段（通道/事件/日志/落盘）各自 id 可跳转，且背板一律 Tier 3；
//   · L2 规则自检必须折叠 —— 它是规则参考，不是实时遥测；
//   · 没有样本时结论说「还没问到」，不得出现「全部正常」。

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import type { ReactNode } from 'react';
import DiagnosticsPage from './DiagnosticsPage';
import { useDriverStore } from '@state/driver-store';
import { RB_PROTOCOL_VERSION } from '@protocol/constants';
import type { RbEventList, RbVersion } from '@protocol/types';
import type { RbTransport, Result } from '@bridge/transport';

const version: RbVersion = {
  ProtocolVersion: RB_PROTOCOL_VERSION, Major: 11, Minor: 0, Build: 300,
  IsBlockFilter: 1, Reserved: 0, DriverFlags: 0, Name: 'RAMBlockCache',
  TestSigned: 0, Reserved2: 0, Signer: '',
};

function renderPage() {
  const qc = new QueryClient({
    defaultOptions: { queries: { retry: false, retryDelay: 0, queryFn: () => Promise.reject(new Error('不应被调用')) } },
  });
  const Wrapper = ({ children }: { children: ReactNode }) => (
    <QueryClientProvider client={qc}>{children}</QueryClientProvider>
  );
  return { ...render(<DiagnosticsPage />, { wrapper: Wrapper }), qc };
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
    version,
    transport: {
      getEvents: async () => ({ ok: true, value: { Count: 0, Cursor: 0, Items: [] } }),
      getLog: async () => ({ ok: true, value: { Count: 0, Items: [] } }),
    } as unknown as ReturnType<typeof useDriverStore.getState>['transport'],
  });
  // 落盘查询走 fetch（既有实现，不改端点）
  vi.stubGlobal('fetch', async (input: RequestInfo | URL) => {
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
  });
});

afterEach(() => {
  cleanup();
  useDriverStore.setState(useDriverStore.getInitialState());
  vi.unstubAllGlobals();
});

describe('DiagnosticsPage 版式', () => {
  it('重新握手后从零读取事件，丢弃已取消会话的成功和失败回复', async () => {
    const batch = (id: number, label: string): Result<RbEventList> => ({
      ok: true,
      value: {
        Count: 1, Cursor: id, Reserved: 0,
        Items: [{ Seq: id, OpType: 1, Percent: 50, Cancelable: 0, Phase: 1, RecoveredBytes: 0, StageText: label }],
      },
    });
    let resolveOldEvents: ((result: Result<RbEventList>) => void) | undefined;
    let resolveOldLog: ((result: Awaited<ReturnType<RbTransport['getLog']>>) => void) | undefined;
    const getEvents = vi.fn<RbTransport['getEvents']>()
      .mockResolvedValueOnce(batch(100, '旧会话事件'))
      .mockImplementationOnce(() => new Promise((resolve) => { resolveOldEvents = resolve; }))
      .mockResolvedValueOnce(batch(1, '新会话事件'))
      .mockResolvedValue({ ok: true, value: { Count: 0, Cursor: 1, Reserved: 0, Items: [] } });
    const getLog = vi.fn<RbTransport['getLog']>()
      .mockImplementationOnce(() => new Promise((resolve) => { resolveOldLog = resolve; }))
      .mockResolvedValue({ ok: true, value: { Count: 0, Cursor: 0, Items: [] } });
    useDriverStore.setState({ transport: { ...useDriverStore.getState().transport, getEvents, getLog } });
    const { qc } = renderPage();
    await screen.findByText('旧会话事件');
    act(() => { void qc.invalidateQueries({ queryKey: ['rb', 'events'] }); });
    await waitFor(() => expect(resolveOldEvents).toBeDefined());
    expect(getEvents).toHaveBeenNthCalledWith(2, { Cursor: 100, MaxCount: 64 });

    act(() => { useDriverStore.setState({ phase: 'offline' }); });
    await act(async () => { resolveOldEvents!(batch(101, '迟到的旧事件')); });
    expect(useDriverStore.getState().phase).toBe('offline');
    expect(screen.getByText('驱动连接就绪后读取事件环。')).toBeTruthy();
    expect(screen.queryByText('旧会话事件')).toBeNull();

    act(() => { useDriverStore.setState({ phase: 'online', version }); });
    await screen.findByText('新会话事件');
    expect(getEvents).toHaveBeenNthCalledWith(3, { Cursor: 0, MaxCount: 64 });
    await act(async () => {
      resolveOldLog!({ ok: false, error: { code: 'UNREACHABLE', message: '迟到的旧日志错误' } });
    });
    expect(useDriverStore.getState().phase).toBe('online');
    expect(screen.queryByText('迟到的旧事件')).toBeNull();
    expect(screen.queryByText(/迟到的旧日志错误/)).toBeNull();
  });

  it('打开的日志随目录中的文件增长更新，元数据相同时不重复下载', async () => {
    let files = [{ name: 'daemon.log', size: 10, mtime: 100 }];
    const fetchLog = vi.fn(async () => ({
      ok: true,
      json: async () => {
        const file = files[0];
        if (!file) throw new Error('不应读取已移除的文件');
        return { name: file.name, size: file.size, truncated: false,
          text: file.size === 10 ? '初始正文' : '增长后的正文' };
      },
    }));
    vi.stubGlobal('fetch', async (url: string) => {
      if (url === '/rb/logs/daemon.log') return fetchLog();
      return { ok: true, json: async () => ({ dir: 'logs', exists: true, files }) };
    });
    const { qc } = renderPage();
    fireEvent.click(await screen.findByRole('button', { name: /daemon\.log/ }));
    await screen.findByText('初始正文');

    const updateList = () => act(async () => {
      await qc.invalidateQueries({ queryKey: ['rb', 'logs'], exact: true });
    });
    await updateList();
    expect(fetchLog).toHaveBeenCalledTimes(1);

    files = [{ name: 'daemon.log', size: 20, mtime: 100 }];
    await updateList();
    await screen.findByText('增长后的正文');
    expect(fetchLog).toHaveBeenCalledTimes(2);

    files = [];
    await updateList();
    expect(await screen.findByText('读取失败：文件已从日志目录移除。')).toBeTruthy();
    expect(screen.queryByText('增长后的正文')).toBeNull();
    expect(fetchLog).toHaveBeenCalledTimes(2);
  });

  it('日志目录出错时允许重试，关闭文件后取消未完成的读取', async () => {
    let online = false;
    let pending: AbortSignal | undefined;
    vi.stubGlobal('fetch', async (url: string, init: RequestInit) => {
      if (!online) return { ok: false, status: 500 };
      if (url === '/rb/logs') return {
        ok: true, json: async () => ({ dir: 'logs', exists: true, files: [{ name: 'a.log', size: 1, mtime: 0 }] }),
      };
      pending = init.signal!;
      return new Promise((_, reject) => pending!.addEventListener('abort', () => reject(new Error('aborted'))));
    });
    renderPage();
    await screen.findByText(/读取日志列表失败/);
    expect(screen.queryByText(/暂无落盘日志文件/)).toBeNull();
    online = true;
    fireEvent.click(screen.getByText('重试'));
    const file = await screen.findByRole('button', { name: /a\.log/ });
    fireEvent.click(file);
    await waitFor(() => expect(pending?.aborted).toBe(false));
    fireEvent.click(file);
    await waitFor(() => expect(pending?.aborted).toBe(true));
    expect(useDriverStore.getState().phase).toBe('online');
  });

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

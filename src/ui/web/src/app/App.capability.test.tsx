// @vitest-environment jsdom
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import ConsoleBoot from './ConsoleBoot';

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

function openConsole(fetch: typeof globalThis.fetch) {
  vi.stubGlobal('fetch', fetch);
  vi.stubGlobal('matchMedia', (media: string) => ({
    matches: false,
    media,
    addEventListener: vi.fn(),
    removeEventListener: vi.fn(),
    addListener: vi.fn(),
    removeListener: vi.fn(),
  }));
  const client = new QueryClient({ defaultOptions: { queries: { retry: false, gcTime: 0 } } });
  render(
    <QueryClientProvider client={client}>
      <ConsoleBoot />
    </QueryClientProvider>,
  );
}

it.each([
  {
    response: () => Response.json({ state: 'unknown', reason: 'service_open', code: '0x00000005' }),
    message: '无法确认驱动状态（0x00000005）',
  },
  {
    response: () => new Response(null, { status: 503 }),
    message: '无法读取驱动状态，请刷新重试。',
  },
  {
    response: () => Response.json({ state: 'available', readHits: 56 }),
    message: '无法读取驱动状态，请刷新重试。',
  },
  {
    response: () => Response.json({
      state: 'available', driverVersion: '10.4.1', cacheBudgetMb: 256,
      blockBytes: 65536, readEnabled: true, writeBackEnabled: false, l2Enabled: false,
      eligibleReadRequests: '64', readHits: '56', readHitBytes: '18446744073709551616', cacheBytes: '0',
    }),
    message: '无法读取驱动状态，请刷新重试。',
  },
])('preserves the read-only surface when detection reports $message', async ({ response, message }) => {
  const fetch = vi.fn(async () => response());
  openConsole(fetch);

  expect(await screen.findByText(message)).toBeDefined();
  expect(screen.queryByRole('navigation')).toBeNull();
  expect(screen.queryByRole('button', { name: /打开快捷命令面板/ })).toBeNull();
  expect(fetch.mock.calls).toEqual([['/rb/v12/status', expect.any(Object)]]);
});

it('recovers V12 telemetry from an unsuccessful first probe after refresh', async () => {
  const fetch = vi.fn(async () => new Response(null, { status: 503 }));
  fetch.mockResolvedValueOnce(new Response(null, { status: 503 }));
  fetch.mockResolvedValueOnce(Response.json({
    state: 'unavailable', reason: 'port_not_found', code: '0x80070002',
  }));
  openConsole(fetch);

  await screen.findByText('无法读取驱动状态，请刷新重试。');
  fireEvent.click(screen.getByRole('button', { name: '立即刷新状态与统计' }));
  expect(await screen.findByText('V12 驱动正在运行，遥测端口未启用。')).toBeDefined();
  expect(fetch.mock.calls).toEqual([
    ['/rb/v12/status', expect.any(Object)],
    ['/rb/v12/status', expect.any(Object)],
  ]);
});

it('retries a busy sample and opens V12 without loading old driver controls', async () => {
  const fetch = vi.fn(async () => Response.json({
    state: 'unavailable', reason: 'port_not_found', code: '0x80070002',
  }));
  fetch.mockResolvedValueOnce(Response.json({ error: 'v12_sample_busy' }, { status: 503 }));
  openConsole(fetch);

  expect(await screen.findByText('V12 驱动正在运行，遥测端口未启用。')).toBeDefined();
  expect(screen.queryByRole('navigation')).toBeNull();
  expect(fetch.mock.calls).toEqual([
    ['/rb/v12/status', expect.any(Object)],
    ['/rb/v12/status', expect.any(Object)],
  ]);
});

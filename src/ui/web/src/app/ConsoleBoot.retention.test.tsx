// @vitest-environment jsdom
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { act, useEffect, useState } from 'react';
import { afterEach, expect, it, vi } from 'vitest';
import { v12StatusQueryKey } from '../bridge/v12-status';
import ConsoleBoot from './ConsoleBoot';
import ConsoleFrame from './ConsoleFrame';

const effects = vi.hoisted(() => ({ started: vi.fn(), stopped: vi.fn() }));

vi.mock('./legacy-pages', () => ({ preloadLegacyPage: vi.fn() }));
vi.mock('../hooks/useNativeGlassSync', () => ({ useNativeGlassSync: vi.fn() }));
vi.mock('./router', () => ({
  default: function SettingsFixture() {
    const [draft, setDraft] = useState('');
    useEffect(() => {
      effects.started();
      return () => effects.stopped();
    }, []);
    return (
      <ConsoleFrame refresh={() => {}} connectionLabel="旧版已连接">
        <input aria-label="草稿" value={draft} onChange={(event) => setDraft(event.target.value)} />
      </ConsoleFrame>
    );
  },
}));

afterEach(() => {
  cleanup();
  vi.useRealTimers();
  vi.restoreAllMocks();
  window.localStorage.clear();
  vi.unstubAllGlobals();
  vi.clearAllMocks();
});

it('backs off with telemetry disabled and refreshes immediately when the view returns', async () => {
  vi.useFakeTimers();
  let visibility: DocumentVisibilityState = 'visible';
  vi.spyOn(document, 'visibilityState', 'get').mockImplementation(() => visibility);
  let reason = 'port_not_found';
  const request = vi.fn(async () => Response.json({ state: 'unavailable', reason, code: '0x80070002' }));
  vi.stubGlobal('fetch', request);
  vi.stubGlobal('matchMedia', vi.fn(() => ({
    matches: false, addEventListener: vi.fn(), removeEventListener: vi.fn(),
  })));
  const client = new QueryClient({ defaultOptions: { queries: { gcTime: 0, refetchOnWindowFocus: false } } });
  render(<QueryClientProvider client={client}><ConsoleBoot /></QueryClientProvider>);
  const advance = (duration: number) => act(async () => { await vi.advanceTimersByTimeAsync(duration); });
  const show = (next: DocumentVisibilityState) => act(async () => {
    visibility = next;
    document.dispatchEvent(new Event('visibilitychange', { bubbles: true }));
  });
  await advance(0);
  expect(request).toHaveBeenCalledTimes(1);
  await advance(5000);
  expect(request).toHaveBeenCalledTimes(2);

  await show('hidden');
  await advance(15000);
  expect(request).toHaveBeenCalledTimes(2);
  await show('visible');
  expect(request).toHaveBeenCalledTimes(3);

  reason = 'port_access_denied';
  await act(async () => {
    fireEvent.click(screen.getByRole('button', { name: '立即刷新状态与统计' }));
  });
  expect(request).toHaveBeenCalledTimes(4);
  await advance(2000);
  expect(request).toHaveBeenCalledTimes(5);
});

it('keeps the recovery view glass setting after the legacy console returns', async () => {
  let status = 404;
  const postMessage = vi.fn();
  vi.stubGlobal('chrome', { webview: {
    postMessage, addEventListener: vi.fn(), removeEventListener: vi.fn(),
  } });
  vi.stubGlobal('fetch', vi.fn(async () => new Response(null, { status })));
  vi.stubGlobal('matchMedia', vi.fn(() => ({
    matches: false, addEventListener: vi.fn(), removeEventListener: vi.fn(),
  })));
  window.localStorage.setItem('rbc-glass-preset', 'balanced');
  const client = new QueryClient({ defaultOptions: { queries: { retry: false, gcTime: 0 } } });
  render(<QueryClientProvider client={client}><ConsoleBoot /></QueryClientProvider>);
  await screen.findByText('旧版已连接');

  status = 503;
  await act(async () => { await client.invalidateQueries({ queryKey: v12StatusQueryKey }); });
  await screen.findByText('无法读取驱动状态，请刷新重试。');
  postMessage.mockClear();
  fireEvent.click(screen.getByRole('button', { name: /切换毛玻璃透光度/ }));
  expect(document.documentElement.dataset.rbcGlassPreset).toBe('privacy');

  status = 404;
  await act(async () => { await client.invalidateQueries({ queryKey: v12StatusQueryKey }); });
  await screen.findByText('旧版已连接');
  expect(screen.getByRole('button', { name: /切换毛玻璃透光度/ }).textContent).toBe('玻璃:护眼');
  expect(document.documentElement.dataset.rbcGlassPreset).toBe('privacy');
  expect(window.localStorage.getItem('rbc-glass-preset')).toBe('privacy');
  expect(postMessage.mock.calls.map(([message]) => message)
    .filter((message) => message.type === 'RBC_SET_TRANSLUCENCY')).toEqual([
    { type: 'RBC_SET_TRANSLUCENCY', value: 0.68 },
  ]);
});

it('pauses legacy effects and restores the settings draft after a transient probe failure', async () => {
  let status = 404;
  vi.stubGlobal('fetch', vi.fn(async () => new Response(null, { status })));
  vi.stubGlobal('matchMedia', vi.fn(() => ({
    matches: false, addEventListener: vi.fn(), removeEventListener: vi.fn(),
  })));
  const client = new QueryClient({ defaultOptions: { queries: { retry: false, gcTime: 0 } } });
  render(<QueryClientProvider client={client}><ConsoleBoot /></QueryClientProvider>);

  const draft = await screen.findByRole('textbox', { name: '草稿' });
  fireEvent.change(draft, { target: { value: '2048' } });
  expect(effects.started).toHaveBeenCalledTimes(1);

  status = 503;
  await act(async () => { await client.invalidateQueries({ queryKey: v12StatusQueryKey }); });
  await screen.findByText('无法读取驱动状态，请刷新重试。');
  expect(screen.queryByRole('textbox', { name: '草稿' })).toBeNull();
  expect(effects.stopped).toHaveBeenCalledTimes(1);

  status = 404;
  await act(async () => { await client.invalidateQueries({ queryKey: v12StatusQueryKey }); });
  expect((await screen.findByRole('textbox', { name: '草稿' }) as HTMLInputElement).value).toBe('2048');
  expect(effects.started).toHaveBeenCalledTimes(2);
});

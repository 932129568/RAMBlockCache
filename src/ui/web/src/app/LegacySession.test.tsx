// @vitest-environment jsdom
import { useState } from 'react';
import { QueryClient, QueryClientProvider, skipToken, useQuery } from '@tanstack/react-query';
import { act, cleanup, fireEvent, render, screen } from '@testing-library/react';
import { MemoryRouter } from 'react-router';
import { afterEach, expect, it, vi } from 'vitest';
import { HttpTransport } from '@bridge/http-transport';
import { RB_PROTOCOL_VERSION } from '@protocol/constants';
import { confirmDialog, useConfirm } from '@state/confirm-store';
import { useDriverStore } from '@state/driver-store';
import { getStatsHistory } from '@state/stats-history';
import LegacySession from './LegacySession';
import StatsPoller from './StatsPoller';
import type { RbStats } from '@protocol/types';

vi.mock('@components/ConfirmDialog', () => {
  throw new Error('confirmation chunk unavailable');
});

function renderLegacy(children: Parameters<typeof LegacySession>[0]['children']) {
  const client = new QueryClient({
    defaultOptions: { queries: { retry: false, gcTime: 0, refetchOnWindowFocus: false } },
  });
  return render(
    <QueryClientProvider client={client}>
      <MemoryRouter><LegacySession>{children}</LegacySession></MemoryRouter>
    </QueryClientProvider>,
  );
}

afterEach(() => {
  cleanup();
  useDriverStore.setState(useDriverStore.getInitialState());
  useConfirm.getState().answer(false);
  vi.restoreAllMocks();
  vi.unstubAllGlobals();
  vi.useRealTimers();
});

it('cancels a pending action when driver detection removes the legacy session', async () => {
  useDriverStore.setState({ connect: async () => {} });
  const session = renderLegacy(() => <p>legacy</p>);
  const pending = confirmDialog({ title: '启用', body: '确认后执行' });
  expect(useConfirm.getState().open).toBe(true);

  session.unmount();
  await expect(pending).resolves.toBe(false);
  expect(useConfirm.getState().open).toBe(false);
});

it('cancels current and future confirmations after the dialog chunk fails', async () => {
  vi.spyOn(console, 'error').mockImplementation(() => {});
  useDriverStore.setState({ connect: async () => {} });
  renderLegacy((_state, surfaces) => <>{surfaces}</>);
  let first!: Promise<boolean>;
  act(() => { first = confirmDialog({ title: '启动', body: '确认后执行' }); });
  await screen.findByText('确认窗口加载失败，相关操作已取消。');
  await expect(first).resolves.toBe(false);
  expect(screen.getByRole('button', { name: '重新加载控制台' })).toBeTruthy();

  let second!: Promise<boolean>;
  act(() => { second = confirmDialog({ title: '再次启动', body: '确认后执行' }); });
  await expect(second).resolves.toBe(false);
  expect(useConfirm.getState().open).toBe(false);
});

function LegacyPage() {
  const [draft, setDraft] = useState('');
  const { data: stats } = useQuery<{ ReadReq: number }>({ queryKey: ['rb', 'stats'], queryFn: skipToken });
  return (
    <>
      <input aria-label="设置草稿" value={draft} onChange={(event) => setDraft(event.target.value)} />
      <output aria-label="读取请求">{stats?.ReadReq ?? '—'}</output>
    </>
  );
}

it.each([['/benefit', 250], ['/status', 1000]] as const)(
  'uses one initial interval on %s and then returns to one second',
  async (path, initialMs) => {
    vi.useFakeTimers();
    vi.spyOn(document, 'visibilityState', 'get').mockReturnValue('visible');
    const transport = useDriverStore.getState().transport;
    const sample = { ReadBytes: 1, ReadHitBytes: 0, WriteBytes: 0, WriteCached: 0,
      StripeRead: [], StripeWrite: [] } as unknown as RbStats;
    const request = vi.spyOn(transport, 'getStats').mockResolvedValue({ ok: true, value: sample });
    const volume = vi.spyOn(transport, 'getVolumes').mockResolvedValue({ ok: true, value: { Count: 0, Items: [] } });
    const client = new QueryClient({ defaultOptions: { queries: { gcTime: 0 } } });
    const view = render(<QueryClientProvider client={client}>
      <MemoryRouter initialEntries={[path]}><StatsPoller /></MemoryRouter>
    </QueryClientProvider>);
    const advance = (ms: number) => act(async () => { await vi.advanceTimersByTimeAsync(ms); });
    await advance(0);
    await advance(initialMs - 1);
    expect(request).toHaveBeenCalledTimes(1);
    await advance(1);
    expect(request).toHaveBeenCalledTimes(2);
    await advance(999);
    expect(request).toHaveBeenCalledTimes(2);
    await advance(1);
    expect(request).toHaveBeenCalledTimes(3);
    expect(getStatsHistory().map(s => s.intervalMs)).toEqual([null, initialMs, 1000]);
    expect(volume).toHaveBeenCalledTimes(1);
    view.unmount();
    await advance(2000);
    expect(request).toHaveBeenCalledTimes(3);
    expect(getStatsHistory()).toHaveLength(0);
  },
);

it('only polls stats and volumes after a compatible handshake and stops them after a failed recheck', async () => {
  vi.useFakeTimers();
  vi.spyOn(document, 'visibilityState', 'get').mockReturnValue('visible');
  let versionReply = () => new Response(null, { status: 503 });
  const replyStats = (ReadReq: number) => Response.json({
    status: 0,
    data: {
      ReadReq, ReadHit: 0, ReadBytes: 0, ReadHitBytes: 0, CurBytes: 0, DirtyBytes: 0,
      WriteBytes: 0, WriteCached: 0, StripeRead: [], StripeWrite: [],
      Enabled: 0, SafeMode: 0, PanicActive: 0, EffectiveCacheMB: 0, BootFails: 1,
      CacheReadLatencyUs: 0, DiskReadLatencyUs: 0,
      CacheReadLatP50Us: 0, CacheReadLatP95Us: 0, CacheReadLatP99Us: 0,
      DiskReadLatP50Us: 0, DiskReadLatP95Us: 0, DiskReadLatP99Us: 0, TrimCount: 0,
    },
  });
  let statsReply = () => Promise.resolve(replyStats(0));
  const methods: number[] = [];
  vi.stubGlobal('fetch', async (request: Request) => {
    expect(new URL(request.url).pathname).toBe('/rb/rpc');
    const { method } = await request.json() as { method: number };
    methods.push(method);
    if (method === 10) return versionReply();
    if (method === 7) return Response.json({ status: 0, data: { Count: 0, Items: [] } });
    if (method === 1) return statsReply();
    throw new Error(`Unexpected RPC method ${method}`);
  });
  const replyVersion = (protocol: number) => Response.json({
    status: 0,
    data: {
      ProtocolVersion: protocol, Major: 11, Minor: 0, Build: 300, IsBlockFilter: 1, Reserved: 0,
      DriverFlags: 0, Name: 'RAMBlockCache', TestSigned: 0, Reserved2: 0, Signer: '',
    },
  });
  useDriverStore.setState({ transport: new HttpTransport('http://127.0.0.1:5199/rb') });

  const advance = (ms: number) => act(async () => { await vi.advanceTimersByTimeAsync(ms); });
  renderLegacy((_state, surfaces) => <>{surfaces}<LegacyPage /></>);
  await advance(0);
  expect(useDriverStore.getState().phase).toBe('offline');
  fireEvent.change(screen.getByRole('textbox', { name: '设置草稿' }), { target: { value: '512' } });
  for (let retry = 0; retry < 3; retry += 1) await advance(5000);
  expect(methods.splice(0)).toEqual([10, 10, 10, 10]);

  versionReply = () => replyVersion(RB_PROTOCOL_VERSION + 1);
  await advance(5000);
  expect(useDriverStore.getState()).toMatchObject({
    phase: 'degraded', version: null, lastError: { code: 'PROTO_MISMATCH' },
  });
  expect(methods.splice(0)).toEqual([10]);

  versionReply = () => replyVersion(RB_PROTOCOL_VERSION);
  await advance(5000);
  await advance(0);
  expect(useDriverStore.getState().phase).toBe('online');
  expect(methods.splice(0).sort((left, right) => left - right)).toEqual([1, 7, 10]);
  await advance(1000);
  expect(methods.splice(0)).toEqual([1]);
  expect(screen.getByText(/引导失败计数 1/)).toBeTruthy();
  expect(screen.getByLabelText('读取请求').textContent).toBe('0');

  await advance(27000);
  let finishOldStats!: (response: Response) => void;
  statsReply = () => new Promise<Response>((resolve) => { finishOldStats = resolve; });
  methods.length = 0;
  await advance(1000);
  expect(methods.splice(0)).toEqual([1]);
  versionReply = () => Response.json({ status: 1, message: '驱动拒绝读取版本' });
  // The successful session rechecks after 30 seconds.
  await advance(1000);
  expect(useDriverStore.getState()).toMatchObject({
    phase: 'offline', version: null, lastError: { code: 'NT_STATUS' },
  });
  expect(screen.getByText('驱动拒绝读取版本')).toBeTruthy();
  expect(screen.queryByText(/引导失败计数 1/)).toBeNull();
  const samplesAfterFailure = getStatsHistory().length;
  await act(async () => { finishOldStats(replyStats(123)); });
  await advance(0);
  expect(useDriverStore.getState().phase).toBe('offline');
  expect(screen.getByLabelText('读取请求').textContent).toBe('0');
  expect(getStatsHistory()).toHaveLength(samplesAfterFailure);
  methods.length = 0;
  await advance(5000);
  expect(methods.splice(0)).toEqual([10]);

  versionReply = () => replyVersion(RB_PROTOCOL_VERSION);
  statsReply = () => Promise.resolve(replyStats(456));
  fireEvent.click(screen.getByRole('button', { name: '重试连接' }));
  await advance(0);
  await advance(50);
  expect(methods.sort((left, right) => left - right)).toEqual([1, 7, 10]);
  expect(screen.getByLabelText('读取请求').textContent).toBe('456');
  expect(screen.getByRole<HTMLInputElement>('textbox', { name: '设置草稿' }).value).toBe('512');
});

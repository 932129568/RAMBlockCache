// @vitest-environment jsdom
// src/ui/web/src/features/settings/SettingsPage.layout.test.tsx
//
// 设置页「左锚点目录 + 5 组卡片 + 底部悬浮保存条」的结构契约。
//
// 与 SettingsPage.contract.test.tsx 的分工：
//   · contract.test.tsx 管**字段绑定**（19 个可编辑 + 5 个只读，拆组件时最容易丢）；
//   · 本文件管**结构**（锚点/分组/折叠/保存条/diff 预览），以及两条与"诚实性"
//     有关的判据：
//       1. 块大小只有 5 档，131072 不得出现在任何 option 里；
//       2. MaxCacheIoKB 必须显示「未提供」而不是一个猜的当前值（它不在 RB_CONFIG，
//          桥接也没有通道）。
//
// 另外钉一条行为：场景预设只能改表单（dirty），不能静默写驱动 ——
// 点击后必须出现「将写入 N 项变更」与逐字段 diff，而 setConfig 不被调用。

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import type { ReactNode } from 'react';
import type { RbConfig } from '@protocol/types';
import SettingsPage from './SettingsPage';
import { useDriverStore } from '@state/driver-store';
import { useToastStore } from '@state/toast-store';

const CFG: RbConfig = {
  Enabled: 1,
  ReadCacheEnabled: 1,
  WriteCacheEnabled: 1,
  WriteBack: 0,
  CacheSizeMB: 0,
  FlushIntervalMs: 1000,
  DirtyHighPct: 70,
  DirtyLowPct: 50,
  SystemVolumeCached: 0,
  IdleReclaimEnabled: 1,
  IdleReclaimSec: 30,
  ParallelFlush: 4,
  CachePagingIo: 0,
  WriteRelease: 0,
  Frozen: 0,
  IdleFlush: 0,
  VolumeFilter: ['', '', '', '', '', '', '', ''],
  ReadaheadEnabled: 1,
  ReadaheadWindowKB: 256,
  AutoMemory: 1,
  MemReserveMB: 1024,
  AutoUsePct: 50,
  BlockSize: 65536,
  TinyLFU: 1,
};

const TOC_IDS = ['sec-common', 'sec-memory', 'sec-writeback', 'sec-features', 'sec-boot'];

const setConfig = vi.fn(async () => ({ ok: true, value: undefined }));

function renderPage({ cacheBoot = true } = {}) {
  const qc = new QueryClient({
    defaultOptions: {
      queries: {
        retry: false,
        retryDelay: 0,
        gcTime: 0,
        staleTime: Infinity,
        queryFn: async () => {
          throw new Error('test: 查询应命中预置缓存');
        },
      },
    },
  });
  qc.setQueryData(['rb', 'config'], CFG);
  if (cacheBoot) qc.setQueryData(['rb', 'bootcfg'], { AutoAttach: 0, ResumeOnBoot: 1, ResumeLetters: 'D' });
  const Wrapper = ({ children }: { children: ReactNode }) => (
    <QueryClientProvider client={qc}>{children}</QueryClientProvider>
  );
  return render(<SettingsPage />, { wrapper: Wrapper });
}

beforeEach(() => {
  setConfig.mockClear();
  vi.stubGlobal('fetch', (input: RequestInfo | URL) => {
    const url = String(input);
    if (url.includes('/rb/rbfeat')) {
      return Promise.resolve({
        ok: true,
        status: 200,
        json: async () => ({ stats: { flags: 0 }, l2: 'L2 config: letter=- sizeGB=32 flagsL2=off', excl: '', exe: 'found' }),
      } as unknown as Response);
    }
    if (url.includes('/rb/bootcfg')) {
      return Promise.resolve({
        ok: true,
        status: 200,
        json: async () => ({ AutoAttach: 0, ResumeOnBoot: 1, ResumeLetters: 'D' }),
      } as unknown as Response);
    }
    return Promise.resolve({ ok: true, status: 200, json: async () => ({ code: 0, out: '' }) } as unknown as Response);
  });
  useDriverStore.setState({
    phase: 'online',
    version: {
      ProtocolVersion: 9, Major: 11, Minor: 0, Build: 300, IsBlockFilter: 1,
      Reserved: 0, DriverFlags: 0, Name: 'RAMBlockCache', TestSigned: 0, Reserved2: 0, Signer: '',
    },
    transport: {
      getConfig: async () => ({ ok: true, value: CFG }),
      setConfig,
    } as unknown as ReturnType<typeof useDriverStore.getState>['transport'],
  });
});

afterEach(() => {
  cleanup();
  useToastStore.setState({ items: [] });
  vi.unstubAllGlobals();
});

describe('SettingsPage 锚点目录 + 5 组卡片 + 悬浮保存条', () => {
  it('开机策略读取中、响应字段缺失时不显示假开关，重试成功后才可修改', async () => {
    const original = globalThis.fetch;
    let release!: () => void;
    const pending = new Promise<void>((resolve) => { release = resolve; });
    let recovered = false;
    let writes = 0;
    vi.stubGlobal('fetch', async (url: string, init?: RequestInit) => {
      if (url !== '/rb/bootcfg') return original(url, init);
      if (init?.method === 'POST') writes++;
      await pending;
      return Response.json(recovered
        ? { ok: true, AutoAttach: 1, ResumeOnBoot: 0, ResumeLetters: '' }
        : { ok: true, AutoAttach: 1 });
    });
    renderPage({ cacheBoot: false });
    await screen.findByText('正在读取开机策略…');
    expect(screen.queryByLabelText('开机自动加速所有数据卷')).toBeNull();
    release();
    const retry = await screen.findByRole('button', { name: '重新读取开机策略' });
    expect(screen.queryByLabelText('开机恢复上次加速的卷')).toBeNull();
    recovered = true;
    fireEvent.click(retry);
    const toggle = await screen.findByLabelText<HTMLButtonElement>('开机自动加速所有数据卷');
    expect(toggle.getAttribute('aria-checked')).toBe('true');
    expect(toggle.disabled).toBe(false);
    expect(writes).toBe(0);
  });

  it.each([
    ['unavailable', 'warn', '开机策略已提交，回读失败'],
    ['unchanged', 'warn', '开机策略与请求不一致'],
    ['applied', 'ok', '开机策略已更新'],
  ])('开机策略提交后核对回读值 %s', async (result, tone, title) => {
    const original = globalThis.fetch;
    const writes: string[] = [];
    vi.stubGlobal('fetch', async (url: string, init?: RequestInit) => {
      if (url !== '/rb/bootcfg') return original(url, init);
      if (init?.method === 'POST') {
        writes.push(String(init.body));
        return Response.json({ ok: true });
      }
      if (result === 'unavailable') return new Response(null, { status: 503 });
      return Response.json({ ok: true, AutoAttach: result === 'applied' ? 1 : 0, ResumeOnBoot: 1, ResumeLetters: 'D' });
    });
    renderPage();
    fireEvent.click(await screen.findByLabelText('开机自动加速所有数据卷'));
    await waitFor(() => expect(useToastStore.getState().items).toMatchObject([{ tone, title }]));
    expect(writes).toEqual([JSON.stringify({ AutoAttach: 1 })]);
    if (result === 'unavailable') {
      await screen.findByRole('button', { name: '重新读取开机策略' });
      expect(screen.queryByLabelText('开机自动加速所有数据卷')).toBeNull();
    } else {
      await waitFor(() => expect(screen.getByLabelText('开机自动加速所有数据卷').getAttribute('aria-checked'))
        .toBe(String(result === 'applied')));
    }
  });

  it('原生 Flags 驱动开关显示，L2 修改后仅刷新一次', async () => {
    let reads = 0;
    let writes = 0;
    const original = globalThis.fetch;
    vi.stubGlobal('fetch', async (url: string, init?: RequestInit) => {
      if (url === '/rb/rbfeat') {
        reads++;
        return Response.json({
          stats: { Flags: 0x21 }, exe: 'found', excl: 'UseDefaultExcl=1\r\n  demo.exe',
          l2: 'L2 config: letter=- sizeGB=32 flagsL2=off',
        });
      }
      if (url === '/rb/l2' && init?.method === 'POST') {
        writes++;
        return Response.json({ code: 0 });
      }
      return original(url, init);
    });
    renderPage();
    await waitFor(() => expect(screen.getByLabelText('RB2 PREFETCH').getAttribute('aria-checked')).toBe('true'));
    expect(screen.getByLabelText('RB2 ETW').getAttribute('aria-checked')).toBe('true');
    expect(screen.getByLabelText('RB2 HOT').getAttribute('aria-checked')).toBe('false');
    const before = reads;
    fireEvent.click(screen.getByText('停用'));
    await waitFor(() => expect(writes).toBe(1));
    await waitFor(() => expect(reads).toBe(before + 1));
    await screen.findByText('移除 demo.exe');
    fireEvent.change(screen.getByLabelText('排除进程名'), { target: { value: '1234567890123456' } });
    expect((screen.getByText('加入').closest('button') as HTMLButtonElement).disabled).toBe(true);
    expect(screen.getByText(/ASCII 字符/)).toBeTruthy();
  });

  it('特性统计不可用时禁止写入', async () => {
    const original = globalThis.fetch;
    vi.stubGlobal('fetch', async (url: string, init?: RequestInit) =>
      url === '/rb/rbfeat' ? Response.json({ stats: null, exe: 'found' }) : original(url, init));
    renderPage();
    await screen.findByText(/尚未取得驱动特性状态/);
    expect((screen.getByLabelText('RB2 PREFETCH') as HTMLButtonElement).disabled).toBe(true);
    expect((screen.getByLabelText('UseDefaultExcl') as HTMLButtonElement).disabled).toBe(true);
  });

  it('左锚点目录 5 条，href 与 5 个分组 id 一一对应', async () => {
    renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    const links = screen.getAllByTestId('settings-toc-link');
    expect(links).toHaveLength(5);
    expect(links.map((a) => a.getAttribute('href'))).toEqual(TOC_IDS.map((id) => `#${id}`));
    for (const id of TOC_IDS) {
      expect(document.getElementById(id), `缺少分组 ${id}`).not.toBeNull();
    }
  });

  it('保存条是 Tier 1 且 sticky 贴底', async () => {
    renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    const bar = screen.getByTestId('settings-savebar');
    expect(bar.className).toContain('rbc-tier-1');
    expect(bar.className).toContain('sticky');
    expect(bar.className).toContain('bottom-0');
  });

  it('高阶参数默认折叠（Progressive Disclosure）', async () => {
    renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    const opened = Array.from(document.querySelectorAll('details')).filter((d) => d.open);
    expect(opened).toEqual([]);
  });

  it('块大小只有 5 档，128K 在任何 option 里都不存在', async () => {
    renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    const sel = document.querySelector<HTMLSelectElement>('[name="BlockSize"]');
    expect(sel).not.toBeNull();
    const values = Array.from(sel!.options).map((o) => Number(o.value));
    expect(values).toEqual([4096, 8192, 16384, 32768, 65536]);
    expect(document.body.textContent ?? '').not.toContain('128 KB');
  });

  it('MaxCacheIoKB 显示「未提供」且不给输入框（不在 RB_CONFIG，桥接无通道）', async () => {
    renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    expect(document.body.textContent ?? '').toContain('MaxCacheIoKB');
    expect(document.body.textContent ?? '').toContain('未提供');
    expect(document.querySelector('[name="MaxCacheIoKB"]')).toBeNull();
  });

  it('场景预设只改表单：出现 diff 预览，且不调用 setConfig', async () => {
    renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    fireEvent.click(screen.getByRole('button', { name: '只读加速' }));
    await waitFor(() => {
      expect(screen.getByTestId('settings-savebar').textContent ?? '').toContain('将写入');
    });
    const bar = screen.getByTestId('settings-savebar').textContent ?? '';
    // 写缓存 1 → 0 必须出现在逐字段 diff 里
    expect(bar).toContain('写缓存');
    expect(bar).toContain('差异预览');
    expect(setConfig).not.toHaveBeenCalled();
  });

  it('液态玻璃外观是只读能力读数，不提供假开关', async () => {
    renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    expect(document.body.textContent ?? '').toContain('rbc-host-transparent');
    expect(document.body.textContent ?? '').toContain('没有「关闭玻璃」的用户设置项');
  });
});

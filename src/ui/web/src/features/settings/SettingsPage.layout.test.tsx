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

function renderPage() {
  const qc = new QueryClient({
    defaultOptions: {
      queries: {
        retry: false,
        gcTime: 0,
        staleTime: Infinity,
        queryFn: async () => {
          throw new Error('test: 查询应命中预置缓存');
        },
      },
    },
  });
  qc.setQueryData(['rb', 'config'], CFG);
  qc.setQueryData(['rb', 'bootcfg'], { AutoAttach: 0, ResumeOnBoot: 1, ResumeLetters: 'D' });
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
    transport: {
      getConfig: async () => ({ ok: true, value: CFG }),
      setConfig,
    } as unknown as ReturnType<typeof useDriverStore.getState>['transport'],
  });
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('SettingsPage 锚点目录 + 5 组卡片 + 悬浮保存条', () => {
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

// @vitest-environment jsdom
// src/ui/web/src/features/volumes/VolumesPage.layout.test.tsx
//
// 卷页「批量条 + 2 列卡片」的结构契约，以及**判据不一致必须被显示**这条诚实性判据。
//
// 为什么单测要看这一点：
//   驱动展示侧（rbfeat.c:862-868）只要「读关 || 写关」就把整卷判成
//   RB_BYPASS_DIRECTION；而实际 I/O 路径（rbio.c:436-443）是分方向判的。
//   只开读的卷，展示侧会谎报"不可加速"。这个已知缺陷不改驱动（本轮只做 UI），
//   那就必须保证 UI 不会原样转述那条错误结论 —— 所以用断言钉住：
//   卡上必须同时出现「读可用 / 写直通」与「判据不一致」提示。

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { cleanup, render, screen, waitFor } from '@testing-library/react';
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import { MemoryRouter } from 'react-router';
import type { ReactNode } from 'react';
import type { RbConfig, RbStats, RbVolumeList } from '@protocol/types';
import VolumesPage from './VolumesPage';
import { useDriverStore } from '@state/driver-store';

const VOLUMES: RbVolumeList = {
  Count: 2,
  Items: [
    {
      Letter: 'D',
      Attached: 1,
      ReadEnabled: 1,
      WriteEnabled: 0, // 只开读 —— 触发判据不一致
      IsSystem: 0,
      CapacityMB: 500_000,
      FreeMB: 0,
      Bound: 1,
      WriteMode: 0,
      LogicalSectorBytes: 512,
      PhysicalSectorBytes: 4096,
    },
    {
      Letter: 'E',
      Attached: 0,
      ReadEnabled: 1,
      WriteEnabled: 1,
      IsSystem: 0,
      CapacityMB: 100_000,
      FreeMB: 0,
      Bound: 1,
      WriteMode: 2,
      LogicalSectorBytes: 512,
      PhysicalSectorBytes: 4096,
    },
  ],
};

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

const STATS = { PanicActive: 0, SafeMode: 0, ReadBytes: 1000, ReadHitBytes: 422 } as RbStats;

function renderPage(volumes: RbVolumeList = VOLUMES) {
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
  qc.setQueryData(['rb', 'volumes'], volumes);
  qc.setQueryData(['rb', 'stats'], STATS);
  qc.setQueryData(['rb', 'config'], CFG);
  const Wrapper = ({ children }: { children: ReactNode }) => (
    <MemoryRouter>
      <QueryClientProvider client={qc}>{children}</QueryClientProvider>
    </MemoryRouter>
  );
  return render(<VolumesPage />, { wrapper: Wrapper });
}

beforeEach(() => {
  vi.stubGlobal('fetch', (input: RequestInfo | URL) => {
    const url = String(input);
    if (url.includes('/rb/rbfeat')) {
      return Promise.resolve({
        ok: true,
        status: 200,
        json: async () => ({ exe: 'found', stats: { flags: 4 }, l2: 'L2 config: letter=D sizeGB=16 flagsL2=on', excl: '' }),
      } as unknown as Response);
    }
    return Promise.resolve({ ok: true, status: 200, json: async () => ({}) } as unknown as Response);
  });
  useDriverStore.setState({
    phase: 'online',
    transport: {
      getConfig: async () => ({ ok: true, value: CFG }),
      getVolumes: async () => ({ ok: true, value: VOLUMES }),
      attachVolume: async () => ({ ok: true, value: undefined }),
      setVolume: async () => ({ ok: true, value: undefined }),
    } as unknown as ReturnType<typeof useDriverStore.getState>['transport'],
  });
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('VolumesPage 批量条 + 2 列卡片', () => {
  it('顶部批量条四件套：全开 / 全停 / 刷新 / 开机策略', () => {
    renderPage();
    expect(screen.getByRole('button', { name: /全开数据卷/ })).toBeTruthy();
    expect(screen.getByRole('button', { name: /全停/ })).toBeTruthy();
    expect(screen.getByRole('button', { name: '刷新' })).toBeTruthy();
    expect(screen.getByRole('button', { name: '开机策略' })).toBeTruthy();
  });

  it('网格是 2 列自适应，且每个卷一张卡', () => {
    renderPage();
    const grid = screen.getByTestId('volume-grid');
    expect(grid.className).toContain('lg:grid-cols-2');
    expect(screen.getAllByTestId('volume-card')).toHaveLength(2);
  });

  it('单卡三区齐全：热开关 / 读 / 写 / 写模式 / L2 归属', async () => {
    renderPage();
    expect(screen.getByRole('switch', { name: '卷 D 热开关' })).toBeTruthy();
    expect(screen.getByRole('switch', { name: '卷 D 读缓存开关' })).toBeTruthy();
    expect(screen.getByRole('switch', { name: '卷 D 写缓存开关' })).toBeTruthy();
    expect(screen.getByRole('combobox', { name: '卷 D 写模式' })).toBeTruthy();
    // L2 归属来自 /rb/rbfeat 文本解析（异步），等它落到卡上
    await waitFor(() => {
      const card = screen.getAllByTestId('volume-card')[0]!;
      expect(card.textContent ?? '').toContain('L2 容器所在卷');
    });
  });

  it('诚实性：只开读的卷不得被转述为「完全不可加速」，必须同时给出两方向', () => {
    renderPage();
    const card = screen.getAllByTestId('volume-card')[0]!;
    const text = card.textContent ?? '';
    expect(text).toContain('命中方向');
    expect(text).toContain('读');
    expect(text).toContain('可命中');
    expect(text).toContain('直通');
    expect(text).toContain('判据不一致');
    expect(text).toContain('rbfeat.c');
    expect(text).toContain('rbio.c');
    // 必须先声明这是本地推导，不能冒充驱动回报
    expect(text).toContain('本地推导');
    expect(text).toContain('VOLSTATUS');
  });

  it('未接管的卷给出原因码 2 与下一步动作', () => {
    renderPage();
    const card = screen.getAllByTestId('volume-card')[1]!;
    const text = card.textContent ?? '';
    expect(text).toContain('原因码 2');
    expect(text).toContain('热开启');
  });

  it('没有加速中的卷时「全停」不可点（防误操作）', () => {
    renderPage({
      Count: 1,
      Items: [{ ...VOLUMES.Items[0]!, Attached: 0 }],
    });
    const stop = screen.getByRole('button', { name: /全停/ }) as HTMLButtonElement;
    expect(stop.disabled).toBe(true);
  });
});

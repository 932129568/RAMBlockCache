// @vitest-environment jsdom
// src/ui/web/src/features/status/StatusPage.layout.test.tsx
//
// 状态页三段驾驶舱的结构契约。
//
// 为什么是「结构」而不是「快照」：
//   jsdom 不计算 backdrop-filter / grid，快照只能证明"DOM 长这样"，
//   而本次重构的判据是**层级归属**与**首屏优先级**：
//     · 首屏必须是 4+8 的 12 栅格（左结论 / 右 KPI），且 KPI 是 Tier 3 背板；
//     · 中段必须是 6+6 双栏（L1 预算 / 延迟分位）；
//     · 底段环境摘要必须默认折叠（不抢首屏注意力）；
//     · 零收益形态下页面不得出现「加速中」这种没有数据支撑的措辞。
//   这四条都可以在 DOM 上断言，且拆页/搬组件时不会被误伤。

import { afterEach, beforeEach, describe, expect, it } from 'vitest';
import { cleanup, render, screen } from '@testing-library/react';
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import type { ReactNode } from 'react';
import type { RbStats, RbVersion, RbVolumeList } from '@protocol/types';
import StatusPage from './StatusPage';
import { useDriverStore } from '@state/driver-store';

const MB = 1024 * 1024;

const BASE: RbStats = {
  ReadReq: 0,
  ReadHit: 0,
  ReadBytes: 0,
  ReadHitBytes: 0,
  WriteReq: 0,
  WriteBytes: 0,
  WriteCached: 0,
  WbFlush: 0,
  WbBytes: 0,
  EvictBytes: 0,
  CurBytes: 0,
  DirtyBytes: 0,
  ChunkCount: 0,
  InstanceCount: 0,
  CacheSizeMB: 0,
  EffectiveCacheMB: 0,
  WriteBackMode: 0,
  Enabled: 1,
  SafeMode: 0,
  RmwReads: 0,
  TrimCount: 0,
  IdleReclaimBytes: 0,
  LostDirtyBytes: 0,
  StripeRead: new Array<number>(64).fill(0),
  StripeWrite: new Array<number>(64).fill(0),
  StripeCount: 64,
  PressureLevel: 0,
  DynamicLimitMB: 0,
  AvailablePhysMB: 0,
  PeakBytes: 0,
  ReadaheadBytes: 0,
  ReadaheadHitBytes: 0,
  PressureShrinkBytes: 0,
  ReadaheadActive: 0,
  PanicActive: 0,
  BootFails: 0,
  DirtySnapshotMB: 0,
  CacheReadLatencyUs: 0,
  DiskReadLatencyUs: 0,
  CacheReadLatP50Us: 0,
  CacheReadLatP95Us: 0,
  CacheReadLatP99Us: 0,
  DiskReadLatP50Us: 0,
  DiskReadLatP95Us: 0,
  DiskReadLatP99Us: 0,
  EngineBlockSize: 0,
  GeometryRebuildCount: 0,
  GeometryRebuildLastStatus: 0,
  GeometryRebuildInProgress: 0,
  LastGeometryRebuildUtc: 0,
};

const VOLUMES: RbVolumeList = {
  Count: 2,
  Items: [
    {
      Letter: 'D',
      Attached: 1,
      ReadEnabled: 1,
      WriteEnabled: 1,
      IsSystem: 0,
      CapacityMB: 500000,
      FreeMB: 0,
      Bound: 1,
      WriteMode: 0,
      LogicalSectorBytes: 512,
      PhysicalSectorBytes: 4096,
    },
  ],
};

const VERSION: RbVersion = {
  ProtocolVersion: 106,
  Major: 1,
  Minor: 1,
  Build: 19,
  IsBlockFilter: 1,
  Reserved: 0,
  DriverFlags: 0,
  Name: 'RAMBlockCache',
  TestSigned: 1,
  Reserved2: 0,
  Signer: 'RBC Test Signer',
};

/** 本机实测形态：命中计数非零，但占用与回写都是 0 */
const ZERO_BENEFIT: RbStats = {
  ...BASE,
  ReadReq: 9000,
  ReadHit: 4300,
  ReadBytes: 900 * MB,
  ReadHitBytes: 380 * MB,
};

function renderPage(stats?: RbStats) {
  const qc = new QueryClient({
    defaultOptions: {
      queries: {
        retry: false,
        gcTime: 0,
        staleTime: Infinity,
        /* 页面本身用 enabled:false 观察 StatsPoller 写入的缓存；测试预先
         * setQueryData 后不需要任何真实请求。这里给一个必定失败的兜底
         * queryFn，仅用于消除 React Query「没有 queryFn」的告警 ——
         * 一旦它真的被调用，断言会因为渲染到错误分支而失败，不会被掩盖。 */
        queryFn: async () => {
          throw new Error('test: 查询应命中预置缓存，不应发起请求');
        },
      },
    },
  });
  if (stats) qc.setQueryData(['rb', 'stats'], stats);
  qc.setQueryData(['rb', 'volumes'], VOLUMES);
  const Wrapper = ({ children }: { children: ReactNode }) => (
    <QueryClientProvider client={qc}>{children}</QueryClientProvider>
  );
  return render(<StatusPage />, { wrapper: Wrapper });
}

beforeEach(() => {
  useDriverStore.setState({
    phase: 'online',
    version: VERSION,
  });
});

afterEach(() => {
  cleanup();
});

describe('StatusPage 三段驾驶舱结构', () => {
  it('旧回包缺失压力和预算时明确标为未提供', () => {
    const sample = { ...BASE, EffectiveCacheMB: 512 };
    Reflect.deleteProperty(sample, 'PressureLevel');
    Reflect.deleteProperty(sample, 'DynamicLimitMB');
    renderPage(sample);
    const text = screen.getByTestId('status-budget').textContent;
    expect(text).toContain('动态预算未提供');
    expect(text).toContain('压力档位未提供');
    expect(text).not.toContain('undefined');
  });

  it('分片计数显示内核上报的累计字节数', () => {
    renderPage({ ...BASE, StripeRead: [4096], StripeWrite: [1024] });
    expect(screen.getByTitle(/#0 READ 4,096 字节/)).toBeTruthy();
    expect(screen.getByTitle(/#0 WRITE 1,024 字节/)).toBeTruthy();
  });

  it.each(['offline', 'degraded'] as const)('未取得统计时，%s 停止显示加载占位', (phase) => {
    useDriverStore.setState({ phase, version: null });
    const view = renderPage();
    expect(screen.getByText('驱动恢复连接后将显示统计。')).toBeTruthy();
    expect(view.container.querySelector('[aria-busy]')).toBeNull();
  });

  it('L1 首屏：左 4 栏结论卡（Tier 2）+ 右 8 栏 2×3 KPI（Tier 3）', () => {
    renderPage(ZERO_BENEFIT);
    const hero = screen.getByTestId('status-hero');
    expect(hero.className).toContain('rbc-tier-2');
    expect(hero.className).toContain('lg:col-span-4');

    const grid = screen.getByTestId('kpi-grid');
    expect(grid.className).toContain('lg:col-span-8');
    expect(grid.className).toContain('grid-cols-2');
    expect(grid.className).toContain('xl:grid-cols-3');

    const tiles = screen.getAllByTestId('kpi-tile');
    expect(tiles, '首屏必须是 6 个核心 KPI（2×3）').toHaveLength(6);
    // Tier 3：数据背板不得再带玻璃类（否则 Tier 2 上叠出第二层模糊）
    for (const t of tiles) {
      expect(t.className).toContain('rbc-tier-3');
      expect(t.className).not.toContain('rbc-card');
    }
  });

  it('L2 中段：L1 预算与延迟分位各占 6 栏', () => {
    renderPage(ZERO_BENEFIT);
    const budget = screen.getByTestId('status-budget');
    const latency = screen.getByTestId('status-latency');
    expect(budget.className).toContain('lg:col-span-6');
    expect(latency.className).toContain('lg:col-span-6');
    // L1 水位：上限为 0 时必须显式说明，且不得画进度条（0 分母会产生假读数）
    expect(screen.queryByRole('progressbar')).toBeNull();
    expect(budget.textContent ?? '').toContain('生效上限为 0 MB');
  });

  it('L2 水位：上限 >0 时给出可访问的 progressbar', () => {
    renderPage({ ...ZERO_BENEFIT, EffectiveCacheMB: 4096, CurBytes: 1024 * MB });
    const bar = screen.getByRole('progressbar', { name: 'L1 缓存占用率' });
    expect(bar.getAttribute('aria-valuenow')).toBe('25');
  });

  it('L3 底段：环境摘要默认折叠（details 不带 open）', () => {
    renderPage(ZERO_BENEFIT);
    const details = screen.getByTestId('status-env');
    expect(details.tagName).toBe('DETAILS');
    expect((details as HTMLDetailsElement).open).toBe(false);
    // 折叠不等于不渲染：桥接没有的通道必须写明「未提供」，不能悄悄省略
    expect(details.textContent ?? '').toContain('DeploySeq');
    expect(details.textContent ?? '').toContain('未提供');
  });

  it('诚实性：零收益形态不得出现「加速中」，必须说清命中计数是历史累计', () => {
    renderPage(ZERO_BENEFIT);
    const verdict = screen.getByTestId('status-verdict').textContent ?? '';
    expect(verdict).not.toContain('加速中');
    expect(verdict).not.toContain('正在服务');
    expect(verdict).toContain('没有吸收任何数据');
    const hero = screen.getByTestId('status-hero').textContent ?? '';
    expect(hero).toContain('历史累计');
    expect(hero).toContain('没有缓存收益');
  });

  it('环形仪用字节口径，次数口径只在副标题出现（两个口径不混用）', () => {
    renderPage(ZERO_BENEFIT);
    // 380MB / 900MB ≈ 42.2%；4300 / 9000 ≈ 47.8%
    const donut = screen.getByRole('img', { name: /字节命中率/ });
    expect(donut.getAttribute('aria-label')).toContain('42.2%');
    expect(screen.getByTestId('status-hero').textContent ?? '').toContain('次数 47.8%');
  });
});

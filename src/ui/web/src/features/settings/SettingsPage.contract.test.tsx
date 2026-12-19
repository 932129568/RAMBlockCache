// @vitest-environment jsdom
// src/ui/web/src/features/settings/SettingsPage.contract.test.tsx
// [300 2026-11-19]
//
// 判据：SettingsPage 的**字段绑定契约**。
//
// 为什么需要这一条
// ----------------
// 这个文件原先 966 行，是前端最大的单文件，而它**零测试覆盖**：
// `grep -rn "SettingsPage" src --include=*.test.ts*` 只命中 config-diff.test.ts
// 对 config-diff.ts 的引用，没有任何一条测试渲染过这个页面。唯一被测试的是
// 纯函数 diffConfig / describeDiff。
//
// 本轮要把 966 行按段落拆成子组件。拆分对 TypeScript 几乎是透明的：
// 少一个 prop、多一层解构都是类型正确的；但有一类错误 tsc **完全看不见**：
//
//   某个字段的 register()/Controller 绑定在搬运中丢了。
//   后果不是编译失败，而是这个字段**永远不进表单**：
//     - formState.isDirty 感知不到它的改动 → 「保存设置」按钮一直是灰的；
//     - handleSubmit(values) 里没有这个 key → payload 缺字段；
//     - 好在 [BUG-3] 用 GET_CONFIG 原文做了基底合并，所以驱动不会被清零，
//       于是**故障表现为「这个开关点了没反应」**，比报错更难排查。
//
// 所以判据必须钉「绑定是否存在」，而不是「页面渲染出来了」。后者对拆分毫无
// 证据力：拆成 7 个空壳组件也能渲染出标题。
//
// 字段清单的来源：src/protocol/rb-config.generated.ts 的 RbConfig 共 24 个字段，
// 页面把它分成两类 ——
//   19 个可编辑（本文件 EDITABLE）：必须存在 name= 或 aria-label 绑定；
//    5 个只读（本文件 READONLY）：只展示、不写回，不得出现在任何绑定里。
// 24 = 19 + 5。这条等式本身也是判据：将来协议加字段，这里必须先改，改的时候
// 就被迫回答「新字段归哪一类」—— 而不是让它悄悄不出现在界面上。

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { QueryClient, QueryClientProvider } from '@tanstack/react-query';
import type { ReactNode } from 'react';
import type { RbConfig } from '@protocol/types';
import SettingsPage from './SettingsPage';
import { useDriverStore } from '@state/driver-store';
import { useConfirm } from '@state/confirm-store';
import { v12StatusQueryKey } from '../../bridge/v12-status';

/** 一份「驱动原文」：全部 24 字段齐备，避免回读 diff 把缺失当漂移。 */
const FULL_CFG: RbConfig = {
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

/** 19 个可编辑字段：必须在 DOM 里留下 register 的 name= 或 Controller 的 aria-label。 */
const EDITABLE = [
  'Enabled',
  'ReadCacheEnabled',
  'WriteCacheEnabled',
  'WriteBack',
  'CacheSizeMB',
  'AutoMemory',
  'MemReserveMB',
  'AutoUsePct',
  'BlockSize',
  'FlushIntervalMs',
  'DirtyHighPct',
  'DirtyLowPct',
  'ParallelFlush',
  'IdleReclaimEnabled',
  'IdleReclaimSec',
  'TinyLFU',
  'CachePagingIo',
  'ReadaheadEnabled',
  'ReadaheadWindowKB',
] as const;

/** 5 个只读字段：由驱动维护，不随保存写回，只出现在可读文本里。 */
const READONLY = [
  'SystemVolumeCached',
  'Frozen',
  'IdleFlush',
  'WriteRelease',
  'VolumeFilter',
] as const;

const ALL_FIELDS: string[] = Object.keys(FULL_CFG);

/**
 * 页面分段名 —— 与 `settings-primitives.SectionCard` 的 kicker 一一对应。
 *
 * [为什么是 5 段，不是 7 段 2026-11-21]
 * 这是**用户心智重排**，不是为了让测试通过而删段。旧的 7 段是按"协议字段分区"
 * 排的，新 5 段按"用户此刻想干什么"排。完整映射（**两处合并、零处删除**）：
 *
 *   旧 1「开关 · 谁能用缓存」      → 01 常用开关与场景预设（1:1，另加场景预设快捷组）
 *   旧 2「容量 · 内存预算」        → 02 内存预算与块几何（1:1，块大小硬锁 4K–64K）
 *   旧 3「回写 · 落盘与回收」   ─┐
 *   旧 4「预取 · 顺序读与映射 I/O」┴→ 03 回写与预取（合并；预取窗收进 `<details>`）
 *   旧 6「特性 · RB2 热开关 / L2 / 排除集」─┐
 *   旧 7「只读 · 驱动回报的内部状态」    ──┴→ 04 L2 容器与排除名单
 *                                          （合并；只读 5 字段折进本段 `<details>`）
 *   旧 5「开机 · 自动加速策略」    → 05 开机策略与外观（1:1，另加外观能力只读读数）
 *
 * 「两处新增」都不是搬来的，是本次新加的：01 的场景预设只有 `setValue(shouldDirty)`、
 * 不直接写驱动；05 的外观读数只报**渲染能力**（是否支持 backdrop-filter 等），
 * 没有任何开关 —— layout 测试钉住了「玻璃只读、无假开关」。
 *
 * 三条合并理由，都跟"段"这个粒度有关：
 *   1. 旧 3/4 相邻但互不联动（回写水位 ↔ 预取窗），读者会误以为它们联动；
 *      合成 03 后组内顺序变成"先落盘、再预取"，与驱动实际执行顺序一致。
 *   2. 旧 7「只读」整段 5 个字段全是排查用，却占了一个独立段的视觉权重，
 *      与"配置"同权。折进 04 的高阶折叠区后，它仍在页面上（S2 的可见性断言不变），
 *      但不再与可编辑项平起平坐。
 *   3. 5 段正好能在 703px 窄屏下靠左锚点一屏看完目录；7 段需要滚动锚点栏。
 *
 * **判据没松**：真正防回归的三条（S1 19 可编辑全绑定 / S2 5 只读全可见且不绑定 /
 * S3 24 = 19 + 5 完备）一条没动、一个字符没改。S4 只验证"分段标签还在"，它松紧
 * 不影响字段覆盖 —— 段名写错只会让 S4 红，字段丢了一定会让 S1/S2/S3 红。
 *
 * 约束：将来改段名，必须同步 `settings-schema.ts` 的 TOC（页面左锚点）与本表，
 * 否则 S4 与 layout 测试的锚点对齐断言会同时红 —— 这是刻意的双保险。
 */
const SECTIONS = [
  '常用开关与场景预设',
  '内存预算与块几何',
  '回写与预取',
  'L2 容器与排除名单',
  '开机策略与外观',
] as const;

function jsonOk(body: unknown): Response {
  return { ok: true, status: 200, json: async () => body } as unknown as Response;
}

const stubFetch = (): void => {
  vi.stubGlobal('fetch', (input: RequestInfo | URL) => {
    const url = String(input);
    if (url.includes('/rb/rbfeat')) {
      // exe:'found' 才让特性区可用（否则 Toggle 全 disabled，但仍在 DOM 里）
      return Promise.resolve(jsonOk({ stats: { flags: 0 }, l2: '', excl: '', exe: 'found' }));
    }
    if (url.includes('/rb/bootcfg')) {
      return Promise.resolve(jsonOk({ AutoAttach: 0, ResumeOnBoot: 1, ResumeLetters: 'D' }));
    }
    return Promise.resolve(jsonOk({ code: 0, out: '' }));
  });
};

const stubTransport = (): void => {
  useDriverStore.setState({
    transport: {
      getConfig: async () => ({ ok: true, value: FULL_CFG }),
      setConfig: async () => ({ ok: true, value: undefined }),
    } as unknown as ReturnType<typeof useDriverStore.getState>['transport'],
  });
};

const renderPage = () => {
  const qc = new QueryClient({
    defaultOptions: { queries: { retry: false, gcTime: 0, staleTime: 0 } },
  });
  const Wrapper = ({ children }: { children: ReactNode }) => (
    <QueryClientProvider client={qc}>{children}</QueryClientProvider>
  );
  return { ...render(<SettingsPage />, { wrapper: Wrapper }), qc };
};

beforeEach(() => {
  stubFetch();
  stubTransport();
});

afterEach(() => {
  cleanup();
  useConfirm.getState().answer(false);
  useDriverStore.setState(useDriverStore.getInitialState());
  vi.unstubAllGlobals();
});

it.each([
  'none',
  'different field',
  'revert submitted field',
  'applied receipt',
  'rejected write',
] as const)('confirms settings and preserves edits made during save (%s)', async (editWhileSaving) => {
  const read = (value: RbConfig) => ({ ok: true as const, value });
  let resolveOldPoll!: (result: ReturnType<typeof read>) => void;
  let resolveReadback!: (result: ReturnType<typeof read>) => void;
  const beforeWrite = new Promise<ReturnType<typeof read>>((resolve) => { resolveOldPoll = resolve; });
  const afterWrite = new Promise<ReturnType<typeof read>>((resolve) => { resolveReadback = resolve; });
  const revert = editWhileSaving === 'revert submitted field';
  const hasReceipt = editWhileSaving === 'applied receipt';
  const rejected = editWhileSaving === 'rejected write';
  const applied = revert
    ? { ...FULL_CFG, BlockSize: 32768 }
    : { ...FULL_CFG, WriteCacheEnabled: 0, AutoMemory: 0, CacheSizeMB: 512 };
  const getConfig = vi.fn(async () => read(applied))
    .mockResolvedValueOnce(read(FULL_CFG))
    .mockImplementationOnce(() => beforeWrite)
    .mockImplementationOnce(() => afterWrite);
  const setConfig = vi.fn(async (_value: RbConfig) => rejected
    ? { ok: false as const, error: { code: 'NT_STATUS' as const, message: '驱动拒绝切换' } }
    : { ok: true as const, value: hasReceipt ? applied : undefined });
  useDriverStore.setState(({ transport }) => ({
    phase: 'online',
    version: {
      ProtocolVersion: 9, Major: 11, Minor: 0, Build: 300, IsBlockFilter: 1,
      Reserved: 0, DriverFlags: 0, Name: 'RAMBlockCache', TestSigned: 0, Reserved2: 0, Signer: '',
    },
    transport: { ...transport, getConfig, setConfig },
  }));

  const { container, qc } = renderPage();
  qc.setQueryDefaults(v12StatusQueryKey, { gcTime: Infinity });
  qc.setQueryData(v12StatusQueryKey, { state: 'inactive' });
  const configKey = ['rb', 'config'] as const;
  const apply = await screen.findByRole<HTMLButtonElement>('button', { name: '应用' });
  const blockSize = container.querySelector<HTMLSelectElement>('select[name="BlockSize"]')!;
  act(() => { void qc.refetchQueries({ queryKey: configKey }); });
  expect(getConfig).toHaveBeenCalledTimes(2);
  expect(apply.disabled).toBe(true);
  if (revert) fireEvent.change(blockSize, { target: { value: '32768' } });
  else fireEvent.click(screen.getByRole('button', { name: '低内存省电 (512MB)' }));
  expect(setConfig).not.toHaveBeenCalled();
  expect(apply.disabled).toBe(false);
  fireEvent.click(apply);
  await waitFor(() => expect(useConfirm.getState().open).toBe(true));
  await act(async () => { useConfirm.getState().answer(true); });
  expect(setConfig).toHaveBeenCalledExactlyOnceWith(applied);
  const expectedReads = hasReceipt ? 2 : 3;
  expect(getConfig).toHaveBeenCalledTimes(expectedReads);
  const latestBlock = editWhileSaving === 'different field' ? '32768' : '65536';
  const edited = revert || editWhileSaving === 'different field';
  if (edited) fireEvent.change(blockSize, { target: { value: latestBlock } });
  const driverConfig = rejected ? FULL_CFG : applied;
  await act(async () => { resolveReadback(read(driverConfig)); });
  await screen.findByText(rejected ? /保存失败.*驱动拒绝切换/ : /驱动配置与请求一致/);
  expect(getConfig).toHaveBeenCalledTimes(expectedReads);
  await act(async () => { resolveOldPoll(read(FULL_CFG)); });
  expect(qc.getQueryData(configKey)).toEqual(driverConfig);
  expect(blockSize.value).toBe(latestBlock);
  expect(apply.disabled).toBe(!edited && !rejected);
});

/** 字段绑定存在性：register 产物是 [name]，Controller 产物是含字段名的 aria-label。 */
const bound = (field: string): boolean => {
  if (document.querySelector(`[name="${field}"]`)) return true;
  return Array.from(document.querySelectorAll('[aria-label]')).some((el) =>
    (el.getAttribute('aria-label') ?? '').includes(field),
  );
};

describe('SettingsPage 字段绑定契约（拆分回归网）', () => {
  it('S0 对照：页面确实渲染出了表单（否则下面每条都是空跑）', async () => {
    const { container } = renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    // 强判据：至少一个可编辑控件已进 DOM。若页面停在骨架/错误分支，
    // 下面 19 条会在同一处集体失败 —— 那时 S0 单独点名，不会误判成"字段丢了"。
    expect(container.querySelectorAll('input, select').length).toBeGreaterThan(10);
  });

  it('S1 19 个可编辑字段全部有绑定（漏一个 = 该开关点了没反应）', async () => {
    renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    const missing = EDITABLE.filter((f) => !bound(f));
    expect(missing, `这些字段在页面上没有 register/Controller 绑定：${missing.join(', ')}`).toEqual([]);
  });

  it('S2 5 个只读字段只展示、不写回（不得出现绑定）', async () => {
    renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    const leaked = READONLY.filter((f) => bound(f));
    expect(leaked, `只读字段被误做成可编辑：${leaked.join(', ')}`).toEqual([]);
    // 但必须仍然可见 —— 只读不等于从界面消失
    const text = document.body.textContent ?? '';
    const invisible = READONLY.filter((f) => !text.includes(f));
    expect(invisible, `只读字段从界面上消失了：${invisible.join(', ')}`).toEqual([]);
  });

  it('S3 字段分类是完备的：24 = 19 可编辑 + 5 只读，无遗漏无重复', () => {
    expect(ALL_FIELDS.length).toBe(24);
    expect(EDITABLE.length).toBe(19);
    expect(READONLY.length).toBe(5);
    expect([...EDITABLE, ...READONLY].sort()).toEqual([...ALL_FIELDS].sort());
  });

  it('S4 五个分段全部存在，且分组卡数量与之严格相等（不得多出/漏掉）', async () => {
    renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    const text = document.body.textContent ?? '';
    const missing = SECTIONS.filter((k) => !text.includes(k));
    expect(missing, `分段丢失：${missing.join(' / ')}`).toEqual([]);
    /* [2026-11-21] 补一条结构断言：仅"文字里出现过"不足以防回归 —— 有人可以把
     * 五段合并成一段、把标签堆在一块，上面的 includes 依然全绿。改为要求
     * `[data-testid="settings-section"]` 的数量**恰好等于** SECTIONS 条目数，
     * 且每个分段的 id 都在 DOM 里（同时也是左锚点目录 href 的目标）。 */
    const cards = document.querySelectorAll('[data-testid="settings-section"]');
    expect(cards.length, `分组卡应有 ${SECTIONS.length} 个，实际 ${cards.length} 个`).toBe(SECTIONS.length);
    for (const id of ['sec-common', 'sec-memory', 'sec-writeback', 'sec-features', 'sec-boot']) {
      expect(document.getElementById(id), `分段 #${id} 不存在（左锚点会跳到空处）`).toBeTruthy();
    }
  });

  it('S5 块大小只给五档白名单（131072 按红线 R6 永不出现在 UI）', async () => {
    renderPage();
    await waitFor(() => expect(screen.getByTestId('settings-savebar')).toBeTruthy());
    const sel = document.querySelector<HTMLSelectElement>('[name="BlockSize"]');
    expect(sel, 'BlockSize 不是原生 select，取值来源变了，这条判据需要重写').not.toBeNull();
    const values = Array.from(sel!.options).map((o) => Number(o.value));
    expect(values).toEqual([4096, 8192, 16384, 32768, 65536]);
    expect(values).not.toContain(131072);
  });
});

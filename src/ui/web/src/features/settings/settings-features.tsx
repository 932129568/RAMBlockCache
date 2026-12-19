/**
 * 设置页的「特性」区块（RB2 热开关 / L2 容器 / 进程排除集 / 驱动内部只读状态）。
 *
 * 2026-11-21 从 SettingsPage.tsx 原样搬迁（行为不改），只做三件事：
 *   1. 视觉改到 Tier 3 背板（.rbc-tier-3），不再在 Tier 2 上叠第二层模糊；
 *   2. 把驱动侧「L2 与 WBCOAL 强制互斥」的规则**提前**说明——旧界面只有点了
 *      才从 rbfeatctl 的英文 stderr 里看到 [blocked]（rbfeatctl.c:252-264）；
 *   3. 去掉「等宽数字」那个全仓零定义的类（它渲染成正文比例字体，等于没生效），
 *      改用具名等宽字体族；全仓已无该类的任何使用。
 *
 * 这些开关走 /rb/rbfeat → rbfeatctl.exe flags on|off（写注册表 + RB2_IOCTL_REFRESH），
 * **不经过 SET_CONFIG**，所以它们与底部「保存设置」无关，改动即时生效。
 */

import { useState } from 'react';
import { Badge, Button, Hint, Toggle } from '@components/ui';
import { toast } from '@state/toast-store';
import { parseL2Config } from '../volumes/volume-facts';
import { ReadOnly } from './settings-primitives';

export type RbfeatState = {
  stats: Record<string, number> | null;
  l2: string;
  excl: string;
  exe: string;
} | null;

/** 特性位（driver/rb_common2.h:25-31 的 RB2F_* 宏） */
export const RB2_BITS: Record<string, number> = {
  PREFETCH: 0x1,
  HOT: 0x2,
  L2: 0x4,
  WBCOAL: 0x8,
  MEMGUARD: 0x10,
  ETW: 0x20,
  THERMAL: 0x40,
};

export const RB2_HINTS: Record<'PREFETCH' | 'HOT' | 'THERMAL' | 'ETW' | 'WBCOAL', string> = {
  PREFETCH: '预取引擎开关：读缓存未命中时按窗口向前回填，连续读场景显著提速。实时热生效。',
  HOT: '热区追踪与预热：统计高频访问的磁盘区域，冷启动/重启后优先预热这些区域，让缓存更快进入高命中状态。',
  THERMAL: '温度护栏：监测磁盘温度，过热时自动暂停预取，避免长时间满速预取导致磁盘过热降速。',
  ETW: 'ETW 内核事件遥测：输出驱动内部事件跟踪，供性能分析与问题诊断使用；日常使用无需开启。',
  WBCOAL:
    '回写合写调度：回写模式下按每卷限速节奏把脏数据合并成顺序写落盘，平滑写延迟、减少随机写碎片。与 L2 二级缓存互斥，二者只能开一个。',
};

const L2_MAX_GB = 128;

export function FeatureFlags({
  rbfeat,
  busy,
  onToggle,
}: {
  rbfeat: RbfeatState;
  busy: string | undefined;
  onToggle: (name: string, on: boolean) => void;
}) {
  const flags = rbfeat?.stats?.flags;
  const on = (k: keyof typeof RB2_BITS): boolean =>
    typeof flags === 'number' ? (flags & (RB2_BITS[k] ?? 0)) !== 0 : false;
  const l2On = on('L2') || (rbfeat?.l2 ?? '').includes('flagsL2=on');
  const wbcoalOn = on('WBCOAL');

  return (
    <>
      {(l2On || wbcoalOn) && (
        <p
          className="rounded-[var(--rbc-radius-sm)] px-2.5 py-1.5 text-[11px] leading-relaxed"
          style={{ background: 'var(--rbc-info-bg)', color: 'var(--rbc-info-fg)', border: '1px solid var(--rbc-info-border)' }}
        >
          红线：L2 与 WBCOAL（回写合写）互斥，二者不能同时为 1。当前 L2 {l2On ? '开' : '关'} / WBCOAL {wbcoalOn ? '开' : '关'}；
          驱动会在开启第二个时直接拒绝（rbfeatctl 返回 [blocked]），所以这里不做自动切换。
        </p>
      )}
      {(
        [
          ['PREFETCH', '预取（提升连续读）'],
          ['HOT', '热区预热（冷启动更快命中）'],
          ['THERMAL', '温度护栏（过热暂停预取）'],
          ['ETW', 'ETW 遥测'],
          ['WBCOAL', '回写合写（平滑写延迟）'],
        ] as const
      ).map(([k, label]) => (
        <label
          key={k}
          className="flex items-center justify-between gap-3 text-xs"
          style={{ color: 'var(--rbc-text-secondary)' }}
        >
          <Hint text={RB2_HINTS[k]}>
            {label} · {k}
          </Hint>
          <span className="flex items-center gap-2">
            <span className="font-mono text-[10px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
              0x{RB2_BITS[k]!.toString(16).toUpperCase().padStart(2, '0')}
            </span>
            <Toggle
              checked={on(k)}
              disabled={!!busy || rbfeat?.exe !== 'found'}
              onChange={(b) => onToggle(k, b)}
              ariaLabel={`RB2 ${k}`}
            />
          </span>
        </label>
      ))}
      {rbfeat?.exe !== 'found' && (
        <p className="text-xs" style={{ color: 'var(--rbc-warning-fg)' }}>
          尚未取得驱动特性状态，暂时无法调整开关。
        </p>
      )}
    </>
  );
}

export function L2Manager({ rbfeat, reload }: { rbfeat: RbfeatState; reload: () => void }) {
  const [letter, setLetter] = useState('');
  /* 缺省 32 与驱动 Rb2GetDW(L"L2SizeGB", 32) 及 WPF _l2SizeGb = 32 对齐 */
  const [gb, setGb] = useState(32);
  const [busy, setBusy] = useState(false);
  /* rbfeatctl 不可达时 `rbfeat.l2` 装的是工具自身英文报错，统一显示「不可达」 */
  const parsed = parseL2Config(rbfeat?.l2 ?? '');
  const l2Line =
    rbfeat?.exe !== 'found'
      ? '不可达'
      : (rbfeat?.l2 ?? '').split(String.fromCharCode(13, 10)).filter(Boolean)[0] || '（无输出）';
  const call = (op: string) => {
    setBusy(true);
    fetch('/rb/l2', {
      signal: AbortSignal.timeout(8000),
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify({ op, letter, gb }),
    })
      .then((r) => {
        if (!r.ok) throw new Error(`HTTP ${r.status}`);
        return r.json();
      })
      .then((d) => {
        if (d.code !== 0) toast('danger', `L2 ${op} 失败`, String(d.out ?? '').slice(0, 160));
      })
      .catch((e) => toast('danger', 'L2 请求失败', String(e)))
      .finally(reload)
      .finally(() => setBusy(false));
  };
  const disabled = busy || rbfeat?.exe !== 'found';
  return (
    <>
      <div className="flex flex-wrap items-baseline justify-between gap-3 text-xs">
        <span style={{ color: 'var(--rbc-text-secondary)' }}>
          <Hint text="L2 二级读缓存：内存缓存淘汰下来的热数据写入卷上的容器文件，再次读取时先查 L2、未中再读盘。内存是第一级、L2 是第二级，适合「工作集大于内存但重复读多」的场景。仅 4K 块几何可用、单加速卷、与 WBCOAL 互斥。">
            L2 容器状态
          </Hint>
        </span>
        <span className="flex items-center gap-2">
          {parsed && (
            <Badge tone={parsed.enabled ? 'ok' : 'neutral'}>
              {parsed.enabled ? `已开启 · ${parsed.letter ?? '?'}: · ${parsed.sizeGB} GB` : '未开启'}
            </Badge>
          )}
          <span className="truncate font-mono text-[11px]" style={{ color: 'var(--rbc-text-tertiary)', maxWidth: 360 }}>
            {l2Line}
          </span>
        </span>
      </div>
      <div className="flex flex-wrap items-center gap-2 text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
        <span>容器卷</span>
        <input
          className="rbc-input"
          style={{ width: 64 }}
          maxLength={1}
          value={letter}
          onChange={(e) => setLetter(e.target.value.toUpperCase().replace(/[^A-Z]/g, ''))}
          placeholder="X"
          aria-label="L2 容器卷"
        />
        <span>容量 GB</span>
        <input
          type="number"
          className="rbc-input"
          style={{ width: 88 }}
          min={1}
          /* 上限 128：驱动 RB2_L2_MAX_GB=128（rbL2.c:59）是**静默截断**，
           * WPF 侧也 clamp 在 1–128；Web 放行 512 会让用户以为配了 256GB。 */
          max={L2_MAX_GB}
          value={gb}
          onChange={(e) => { const v = Number(e.target.value); setGb(Math.max(1, Math.min(L2_MAX_GB, Number.isFinite(v) && v > 0 ? v : 1))); }}
          aria-label="L2 容量 GB"
        />
        <span className="text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
          1–{L2_MAX_GB}
        </span>
        <Button tone="secondary" disabled={disabled || !letter || !Number.isInteger(gb)} onClick={() => call('enable')}>
          启用
        </Button>
        <Button tone="ghost" disabled={disabled} onClick={() => call('disable')}>
          停用
        </Button>
      </div>
      <p className="text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
        「停用」会先保存索引再关闭，容器文件保留，可再次启用。
      </p>
    </>
  );
}

export function ExclManager({ rbfeat, reload }: { rbfeat: RbfeatState; reload: () => void }) {
  const [name, setName] = useState('');
  const [busy, setBusy] = useState(false);
  const call = (op: string, extra?: Record<string, unknown>, targetName?: string) => {
    setBusy(true);
    fetch('/rb/excl', {
      signal: AbortSignal.timeout(8000),
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify({ op, name: targetName ?? name.trim(), ...extra }),
    })
      .then((r) => {
        if (!r.ok) throw new Error(`HTTP ${r.status}`);
        return r.json();
      })
      .then((d) => {
        if (d.code !== 0) toast('danger', `排除集 ${op} 失败`, String(d.out ?? '').slice(0, 160));
        else if (op === 'add' && !targetName) setName('');
      })
      .catch((e) => toast('danger', '排除集请求失败', String(e)))
      .finally(reload)
      .finally(() => setBusy(false));
  };
  const useDef = /UseDefaultExcl=(1)/.test(rbfeat?.excl ?? '');
  const entries = (rbfeat?.excl ?? '')
    .split(String.fromCharCode(13, 10))
    .filter((l) => /^  \S/.test(l))
    .map((l) => l.trim());
  const disabled = busy || rbfeat?.exe !== 'found' || !/^UseDefaultExcl=[01]/.test(rbfeat.excl);
  const validName = /^[ -~]{1,15}$/.test(name.trim()) && !/[<>:"/\\|]/.test(name);
  return (
    <>
      <div className="flex items-baseline justify-between gap-3 text-xs">
        <span style={{ color: 'var(--rbc-text-secondary)' }}>
          <Hint text="进程排除集：被排除进程（如杀毒扫描、磁盘碎片整理）的读写绕过缓存直达磁盘，避免它们的海量顺序流量污染缓存、挤掉热数据。内置默认排除：defrag/dfrgui/wbengine/vssadmin/msmpeng。">
            内置排除（defrag/dfrgui/wbengine/vssadmin/msmpeng）
          </Hint>
        </span>
        <Toggle checked={useDef} disabled={disabled} onChange={(b) => call('def', { on: b })} ariaLabel="UseDefaultExcl" />
      </div>
      <div className="flex flex-wrap items-center gap-2 text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
        <span>进程排除</span>
        <input
          className="rbc-input"
          style={{ width: 180 }}
          value={name}
          disabled={busy}
          onChange={(e) => setName(e.target.value)}
          placeholder="如 Weixin.exe"
          aria-label="排除进程名"
        />
        <Button
          tone="secondary"
          disabled={disabled || !validName}
          onClick={() => call('add')}
        >
          加入
        </Button>
        {!!name && !validName && <span role="alert">请输入 1 至 15 个 ASCII 字符的进程名，可使用 * 和 ?。</span>}
      </div>
      <div className="flex flex-wrap items-center gap-1.5 text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
        <span>快捷添加：</span>
        {['devenv.exe', 'cl.exe', 'rustc.exe', 'chrome.exe', 'obs64.exe'].map((proc) => (
          <Button
            key={proc}
            tone="ghost"
            disabled={disabled || entries.some((e) => e.toLowerCase() === proc.toLowerCase())}
            onClick={() => call('add', undefined, proc)}
          >
            +{proc}
          </Button>
        ))}
      </div>
      <p className="text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
        当前自定义排除：{!rbfeat?.excl ? '未提供' : entries.length ? entries.join('、') : '（空）'}
      </p>
      {entries.map((proc) => (
        <Button key={proc} tone="ghost" disabled={disabled} onClick={() => call('del', undefined, proc)}>
          移除 {proc}
        </Button>
      ))}
    </>
  );
}

/** 驱动回报的内部状态：只展示、不写回（5 个只读字段） */
export function InternalState({
  cfg,
}: {
  cfg: { SystemVolumeCached: number; Frozen: number; IdleFlush: number; WriteRelease: number; VolumeFilter: string[] };
}) {
  return (
    <>
      <ReadOnly
        label="SystemVolumeCached"
        value={cfg.SystemVolumeCached}
        hint="Windows 系统盘是否被缓存。出于安全默认不缓存；可在「卷加速」页手动开启。"
      />
      <ReadOnly label="Frozen" value={cfg.Frozen} hint="1=引擎处于冻结/重建窗口，此时 I/O 走旁路。" />
      <ReadOnly label="IdleFlush" value={cfg.IdleFlush} hint="空闲回写开关的当前状态（驱动内部语义）。" />
      <ReadOnly label="WriteRelease" value={cfg.WriteRelease} hint="写释放模式状态（驱动内部语义）。" />
      <ReadOnly
        label="VolumeFilter"
        value={JSON.stringify(cfg.VolumeFilter)}
        hint="卷过滤白名单（本版本驱动不消费此字段；逐卷策略在「卷加速」页设置）。"
        wrap
      />
    </>
  );
}

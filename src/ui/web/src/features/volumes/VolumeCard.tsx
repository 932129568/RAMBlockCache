/**
 * 单卷卡片 —— 3 区结构（2026-11-21 重构）
 *
 *   顶区：盘符 + 状态徽标（系统卷 / 未绑定 / 加速中）+ 热开关
 *   中区：读/写方向可用性条 + 旁路原因中文直译（+ 判据不一致提示）
 *   底区：读/写开关 + 写模式 + L2 归属标识
 *
 * 为什么把"为什么没命中"放在中区而不是悬浮提示
 * ------------------------------------------
 * 改前整页只有「未加速」一个徽标，用户看到的就是「我开了啊，怎么没效果」。
 * 驱动展示侧的原因码（RB_BYPASS_*）虽然当前拿不到（桥接未暴露 VOLSTATUS），
 * 但用 GET_VOLUMES + GET_CONFIG 能按同一顺序推导出来 —— 结论必须写在卡上，
 * 并且**明确标注是本地推导**，不能冒充驱动回报。
 *
 * 视觉层级：本卡是 Tier 2 叙事卡；卡内的方向条与原因块是 Tier 3 数据背板，
 * 不再叠 backdrop-filter（见 styles/tiers.css 的双重模糊守卫）。
 */

import { RB_WRITEMODE, type RbWriteMode } from '@protocol/constants';
import type { RbVolumeInfo } from '@protocol/types';
import { Badge, Toggle } from '@components/ui';
import { l2OwnerText, writemodeText, type L2Config, type VolumeVerdict } from './volume-facts';

const WRITEMODE_HINT: Record<number, string> = {
  [RB_WRITEMODE.THROUGH]: '直写：写同时落盘，断电不丢',
  [RB_WRITEMODE.BACK]: '回写：写先进缓存后台落盘',
  [RB_WRITEMODE.GLOBAL]: '跟随全局写模式',
};

export interface VolumeCardProps {
  v: RbVolumeInfo;
  verdict: VolumeVerdict;
  l2: L2Config | null;
  busy: boolean;
  onToggle: () => void;
  onRead: (on: boolean) => void;
  onWrite: (on: boolean) => void;
  onWriteMode: (mode: RbWriteMode) => void;
}

export default function VolumeCard({
  v,
  verdict,
  l2,
  busy,
  onToggle,
  onRead,
  onWrite,
  onWriteMode,
}: VolumeCardProps) {
  const attached = v.Attached === 1;
  const bound = v.Bound === 1;
  const canToggle = bound && !busy;
  const canEditDirs = bound && !busy && attached;
  const owner = l2OwnerText(l2, v.Letter);

  return (
    <article
      className={`rbc-tier-2 rbc-fade-up flex flex-col gap-3 p-4 ${attached ? 'rbc-card-accent' : ''}`}
      aria-label={`卷 ${v.Letter} 卡片`}
      data-testid="volume-card"
    >
      {/* ---------- 顶区 ---------- */}
      <div className="flex flex-wrap items-center gap-2">
        <span className="font-mono text-2xl leading-none" style={{ color: 'var(--rbc-text-primary)' }}>
          {v.Letter}:
        </span>
        {attached ? <Badge tone="ok">加速中</Badge> : <Badge tone="neutral">未接管</Badge>}
        {v.IsSystem === 1 && <Badge tone="warn">系统卷</Badge>}
        {!bound && <Badge tone="info">未绑定</Badge>}
        <span className="flex-1" />
        <span className="text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
          {v.CapacityMB.toLocaleString('zh-CN')} MB
        </span>
        <Toggle checked={attached} onChange={onToggle} disabled={!canToggle} ariaLabel={`卷 ${v.Letter} 热开关`} />
      </div>

      {/* ---------- 中区：方向可用性 + 旁路直译 ---------- */}
      <div className="rbc-tier-3 flex flex-col gap-2 px-3 py-2.5">
        <div className="flex items-center justify-between gap-2">
          <span className="text-[11px]" style={{ color: 'var(--rbc-text-secondary)' }}>
            命中方向
          </span>
          <span className="text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
            驱动不按卷导出命中率，这里画的是方向可用性
          </span>
        </div>
        <div className="grid grid-cols-2 gap-2">
          <PathBar label="读" usable={verdict.readUsable} />
          <PathBar label="写" usable={verdict.writeUsable} />
        </div>

        <div className="mt-0.5 flex flex-wrap items-center gap-2">
          <Badge tone={verdict.code === 0 ? 'ok' : verdict.basis === 'pending' ? 'neutral' : 'warn'}>
            {verdict.code === 0 ? verdict.name : `${verdict.name} · 原因码 ${verdict.code}`}
          </Badge>
          <span className="text-[10px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
            本地推导（VOLSTATUS 未导出）
          </span>
        </div>
        <p className="text-xs leading-relaxed" style={{ color: 'var(--rbc-text-secondary)' }}>
          {verdict.text}
        </p>
        {verdict.mismatch && (
          <p
            className="rounded-[var(--rbc-radius-sm)] px-2 py-1.5 text-[11px] leading-relaxed"
            style={{ background: 'var(--rbc-info-bg)', color: 'var(--rbc-info-fg)', border: '1px solid var(--rbc-info-border)' }}
          >
            展示判据与实际判据不一致：驱动展示侧（rbfeat.c）把「任一方向关闭」算作整卷不可加速，
            而实际 I/O 路径（rbio.c）只关对应方向。本卡两个方向分开标注，避免被展示侧结论误导。
          </p>
        )}
        {verdict.action && (
          <p className="text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
            处理：{verdict.action}
          </p>
        )}
      </div>

      {/* ---------- 底区：三联控件 + L2 归属 ---------- */}
      <div className="flex flex-wrap items-center gap-x-4 gap-y-2">
        <span className="flex items-center gap-1.5 text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
          读
          <Toggle
            checked={v.ReadEnabled === 1}
            onChange={onRead}
            disabled={!canEditDirs}
            ariaLabel={`卷 ${v.Letter} 读缓存开关`}
          />
        </span>
        <span className="flex items-center gap-1.5 text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
          写
          <Toggle
            checked={v.WriteEnabled === 1}
            onChange={onWrite}
            disabled={!canEditDirs}
            ariaLabel={`卷 ${v.Letter} 写缓存开关`}
          />
        </span>
        <label className="flex items-center gap-1.5 text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
          写模式
          <select
            aria-label={`卷 ${v.Letter} 写模式`}
            value={v.WriteMode}
            disabled={!bound || busy}
            onChange={(e) => { const m = Number(e.target.value); if (Number.isFinite(m)) onWriteMode(m as RbWriteMode); }}
            className="rbc-input text-xs"
            title={WRITEMODE_HINT[v.WriteMode] ?? '跟随全局写模式'}
          >
            <option value={RB_WRITEMODE.THROUGH}>直写</option>
            <option value={RB_WRITEMODE.BACK}>回写</option>
            <option value={RB_WRITEMODE.GLOBAL}>跟随全局</option>
          </select>
        </label>
        <span className="flex-1" />
        <Badge tone={owner.tone}>{owner.badge}</Badge>
      </div>

      <div className="flex flex-wrap items-center gap-x-4 gap-y-1 text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
        {/* 块层过滤器没有文件系统语义，拿不到剩余空间（需 FSCTL）；FreeMB 恒 0，
            显示成 "可用 0 MB" 会被误读为盘满，所以这里不展示该字段。 */}
        <span>扇区 {v.LogicalSectorBytes}/{v.PhysicalSectorBytes} B</span>
        <span>写模式 {writemodeText(v.WriteMode)}</span>
        {!bound && <span style={{ color: 'var(--rbc-warning-fg)' }}>过滤驱动未绑定该卷栈</span>}
      </div>
    </article>
  );
}

/** 单个方向的可命中/直通条：形态 + 文案双通道，不只靠颜色 */
function PathBar({ label, usable }: { label: string; usable: boolean }) {
  return (
    <div>
      <div className="flex items-baseline justify-between text-[11px]">
        <span style={{ color: 'var(--rbc-text-secondary)' }}>{label}</span>
        <span style={{ color: usable ? 'var(--rbc-success-fg)' : 'var(--rbc-text-tertiary)' }}>
          {usable ? '可命中' : '直通'}
        </span>
      </div>
      <div className="mt-1 h-1.5 overflow-hidden rounded-full" style={{ background: 'var(--rbc-track-bg)' }}>
        <div
          className="h-1.5 rounded-full"
          style={{
            width: usable ? '100%' : '18%',
            background: usable ? 'var(--rbc-success-solid)' : 'var(--rbc-border-strong)',
            transition: 'width var(--rbc-dur-240) ease',
          }}
        />
      </div>
    </div>
  );
}

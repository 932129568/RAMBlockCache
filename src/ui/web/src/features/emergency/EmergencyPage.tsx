import { useRef, useState, type ReactNode } from 'react';
import { useQuery } from '@tanstack/react-query';
import type { RbStats } from '@protocol/types';
import { useDriverStore } from '@state/driver-store';
import { confirmDialog } from '@state/confirm-store';
import { toast } from '@state/toast-store';
import { Badge, Icons, PageHeader } from '@components/ui';
import { deriveEmergencyState, type EmergencyActionKey } from './emergency-state';

/**
 * 应急页 —— 四个救援动作 + 当前态 + 执行回执。
 *
 * 这一页的读者通常在系统已经不对劲的时刻打开它，所以三条纪律压过视觉：
 *   ① **一步直达**：按钮点击后只有既有的安全确认框（这是防误触，不是装饰），
 *      没有任何为动效服务的 stagger / 延迟 / 二次弹窗。日期 2026-11-21 的
 *      重构把原 `animationDelay: i * 50ms` 与 motion 悬停位移删掉了 —— 在救援页，
 *      "等一下才出现 / 等一下才响应"本身就是缺陷。
 *   ② **不包装判据**：状态判读只读 `PanicActive` / `SafeMode`（见
 *      emergency-state.ts 头注释），不引入第三套旁路口径（M-2 仍登记在案）。
 *   ③ **不隐藏失败**：`transport` 抛异常也算失败；每次执行都落一条**页面内**
 *      回执（不只依赖会消失的 toast），失败原因原样显示，包括"未提供原因"。
 */

interface Receipt {
  id: number;
  label: string;
  at: number;
  ok: boolean;
  message: string;
}

interface Tile {
  key: EmergencyActionKey;
  label: string;
  hint: string;
  detail: string;
  icon: ReactNode;
  danger: boolean;
  confirm: string;
  action: () => Promise<{ ok: boolean; error?: { message: string } }>;
}

export default function EmergencyPage() {
  const transport = useDriverStore((s) => s.transport);
  const [busy, setBusy] = useState<EmergencyActionKey | null>(null);
  const [receipts, setReceipts] = useState<Receipt[]>([]);
  const receiptSeq = useRef(0);

  /* 只读观察者：与状态页共用 ['rb','stats'] 缓存，不额外发起轮询。 */
  const statsQuery = useQuery<RbStats>({
    queryKey: ['rb', 'stats'],
    enabled: false,
    retry: 0,
  });
  const stats = statsQuery.data;
  const state = deriveEmergencyState(stats);

  const tiles: Tile[] = [
    {
      key: 'panic',
      label: '全局熔断',
      hint: '一切 I/O 立即直通磁盘（数据安全优先的保守动作）',
      detail:
        '熔断=缓存引擎全局旁路：所有读写立即直达磁盘，不再命中缓存。用于排障或紧急避险（例如怀疑磁盘异常时）。完全可逆：解除熔断后缓存恢复工作，期间缓存的统计仍累计。',
      icon: <Icons.shield size={20} />,
      danger: true,
      confirm: '所有 I/O 立即直通磁盘，缓存不再命中（可随时解除）。',
      action: () => transport.panic(),
    },
    {
      key: 'panicClear',
      label: '解除熔断',
      hint: '等自愈世代追平后恢复，超时 fail-closed',
      detail:
        '恢复正常缓存路径：驱动会等待在飞 I/O 的自愈世代追平后再恢复，确保不撕裂数据；超时则拒绝恢复（fail-closed，安全方向）。',
      icon: <Icons.refresh size={20} />,
      danger: false,
      confirm: '驱动将等待自愈世代追平后恢复缓存；超时则拒绝恢复（fail-closed）。',
      action: () => transport.panicClear(),
    },
    {
      key: 'flush',
      label: '立即刷写脏数据',
      hint: '把全部脏块落盘（直写模式下通常无脏数据）',
      detail:
        '把回写模式下尚未落盘的脏数据立即全部写盘（全局 FLUSH）。适合关机前、拔盘前或希望立即落定数据的时刻；直写模式没有脏数据，点击秒回。',
      icon: <Icons.download size={20} />,
      danger: false,
      confirm: '确认立即刷写全部脏数据到磁盘？',
      action: () => transport.flush(),
    },
    {
      key: 'exitSafeMode',
      label: '退出安全模式',
      hint: stats ? (stats.SafeMode === 1 ? '当前处于安全模式' : '当前不在安全模式（驱动按状态响应）') : '当前状态未知',
      detail:
        '安全模式=强制全局直写直到再次进入正常态（放弃回写收益、换取断电零丢失）。退出后恢复原本的写模式。驱动按当前状态响应：不在安全模式时点击无副作用。',
      icon: <Icons.sliders size={20} />,
      danger: false,
      confirm: '确认退出安全模式？',
      action: () => transport.exitSafeMode(),
    },
  ];

  async function run(tile: Tile): Promise<void> {
    if (!(await confirmDialog({ title: tile.label, body: tile.confirm, danger: tile.key === 'panic' }))) {
      return;
    }
    setBusy(tile.key);
    let ok = false;
    let message: string;
    try {
      const result = await tile.action();
      ok = result.ok;
      message = result.ok
        ? '驱动已确认执行（Status=0）'
        : (result.error?.message ?? '驱动返回失败，但未提供原因');
    } catch (e) {
      ok = false;
      message = `请求未完成：${e instanceof Error ? e.message : String(e)}`;
    } finally {
      setBusy(null);
    }
    receiptSeq.current += 1;
    const receipt: Receipt = { id: receiptSeq.current, label: tile.label, at: Date.now(), ok, message };
    setReceipts((prev) => [receipt, ...prev].slice(0, 8));
    if (ok) toast('ok', `${tile.label}：已执行`, message);
    else toast('danger', `${tile.label}失败`, message);
  }

  return (
    <div className="flex flex-col gap-6">
      <PageHeader
        title="应急"
        desc="立即回写落盘、安全模式（强制直写）、熔断（全局旁路）"
        actions={<Badge tone={state.tone}>{state.badge}</Badge>}
      />

      {/* 当前态：Tier 2 叙事玻璃。数据缺失时说「未知」，不说「正常」。 */}
      <section
        className="rbc-tier-2 p-5"
        data-testid="emergency-hero"
        data-emergency-unknown={state.unknown ? 'true' : 'false'}
      >
        <p className="text-sm font-medium" style={{ color: 'var(--rbc-text-primary)' }}>
          {state.headline}
        </p>
        <p className="mt-2 text-xs leading-relaxed" style={{ color: 'var(--rbc-text-secondary)' }}>
          {state.detail}
        </p>
        <p className="mt-3 text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
          判据只有两条：<code className="font-mono">PanicActive</code> 与{' '}
          <code className="font-mono">SafeMode</code>（与「状态」页同一份统计）。误触恢复顺序：
          先「解除熔断」→ 再检查卷页加速态。
        </p>
      </section>

      <section className="rbc-section">
        <div className="rbc-section-head">
          <span className="rbc-kicker">应急操作 · {tiles.length} 项</span>
          <span className="rbc-section-note">点击即进入确认框，无入场延迟 · 执行结果落在下方回执</span>
        </div>
        <div className="grid grid-cols-1 gap-3 sm:grid-cols-2" data-testid="emergency-actions">
          {tiles.map((t) => (
            <button
              key={t.key}
              type="button"
              disabled={busy !== null}
              title={t.detail}
              data-action={t.key}
              data-recommended={state.recommended === t.key ? 'true' : 'false'}
              onClick={() => void run(t)}
              className="rbc-tier-3 flex items-start gap-3 p-4 text-left hover:opacity-90"
              style={{
                cursor: busy ? 'wait' : 'pointer',
                borderColor: t.danger ? 'var(--rbc-danger-border)' : 'var(--rbc-border)',
                background: t.danger ? 'var(--rbc-danger-bg)' : 'var(--rbc-bg-surface)',
              }}
            >
              <span
                className="flex h-9 w-9 shrink-0 items-center justify-center rounded-[var(--rbc-radius-md)]"
                style={{
                  background: t.danger ? 'var(--rbc-danger-bg)' : 'var(--rbc-bg-input)',
                  color: t.danger ? 'var(--rbc-danger-fg)' : 'var(--rbc-accent)',
                }}
                aria-hidden
              >
                {t.icon}
              </span>
              <span className="min-w-0">
                <span className="flex items-center gap-2 text-sm font-medium" style={{ color: 'var(--rbc-text-primary)' }}>
                  {busy === t.key ? '执行中…' : t.label}
                  {state.recommended === t.key && <Badge tone="warn">当前建议</Badge>}
                </span>
                <span className="mt-1 block text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
                  {t.hint}
                </span>
              </span>
            </button>
          ))}
        </div>
      </section>

      {/* 执行回执：toast 会消失，失败原因不能跟着消失。 */}
      <section className="rbc-section">
        <div className="rbc-section-head">
          <span className="rbc-kicker">执行回执</span>
          <span className="rbc-section-note">本次页面会话 · 最近 8 条 · 失败原样显示</span>
        </div>
        <div className="rbc-tier-3 p-4" data-testid="emergency-receipts">
          {receipts.length === 0 ? (
            <p className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
              本页还没有执行过救援动作。执行后的成功/失败都会留在这一栏，刷新页面即清空。
            </p>
          ) : (
            <ul className="flex flex-col gap-1.5 font-mono text-xs">
              {receipts.map((r) => (
                <li key={r.id} className="flex flex-wrap items-baseline gap-x-3 gap-y-0.5">
                  <span style={{ color: 'var(--rbc-text-tertiary)' }}>
                    {new Date(r.at).toLocaleTimeString('zh-CN', { hour12: false })}
                  </span>
                  <span style={{ color: 'var(--rbc-text-primary)' }}>{r.label}</span>
                  <span style={{ color: r.ok ? 'var(--rbc-success-fg)' : 'var(--rbc-danger-fg)' }}>
                    {r.ok ? '成功' : '失败'}
                  </span>
                  <span className="flex-1" style={{ color: 'var(--rbc-text-secondary)' }}>
                    {r.message}
                  </span>
                </li>
              ))}
            </ul>
          )}
        </div>
      </section>

      {/* 故障面快照：stats 为 undefined 时显式占位，不显示 0 值冒充"无故障"。 */}
      <section className="rbc-section">
        <div className="rbc-section-head">
          <span className="rbc-kicker">故障面快照</span>
          <span className="rbc-section-note">连续非干净启动 / 异常关机脏数据上界 / 已确认丢失</span>
        </div>
        <div className="rbc-tier-3 p-4" data-testid="emergency-faultsnapshot">
          {stats ? (
            <div className="flex flex-wrap gap-x-8 gap-y-2 font-mono text-sm" style={{ color: 'var(--rbc-text-secondary)' }}>
              <span>
                BootFails <span style={{ color: 'var(--rbc-text-primary)' }}>{stats.BootFails}</span>
              </span>
              <span>
                脏数据上界{' '}
                <span style={{ color: 'var(--rbc-text-primary)' }}>{stats.DirtySnapshotMB} MB</span>
              </span>
              <span>
                LostDirty{' '}
                <span style={{ color: 'var(--rbc-text-primary)' }}>
                  {stats.LostDirtyBytes.toLocaleString('zh-CN')} B
                </span>
              </span>
            </div>
          ) : (
            <p className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
              尚未取到统计（等待首次轮询或驱动未响应），此处不显示 0 值以免被误读为「无故障」。
            </p>
          )}
        </div>
      </section>
    </div>
  );
}

import { useState } from 'react';
import { useQuery, useQueryClient } from '@tanstack/react-query';
import { useNavigate } from 'react-router';
import { RB_WRITEMODE, type RbWriteMode } from '@protocol/constants';
import type { RbConfig, RbStats, RbVolumeInfo, RbVolumeList } from '@protocol/types';
import { useDriverStore } from '@state/driver-store';
import { confirmDialog } from '@state/confirm-store';
import { toast } from '@state/toast-store';
import { Badge, Button, EmptyState, Icons, PageHeader, SkeletonCard } from '@components/ui';
import { attachDataVolumesWithL1Profile, selectAttachableDataVolumes } from '@bridge/volume-attach-service';
import VolumeCard from './VolumeCard';
import { deriveVolumeVerdict, parseL2Config, writemodeText, type L2Config } from './volume-facts';

/**
 * 加速页（2026-11-21 重构）—— 批量条 + 2 列卷卡片网格
 *
 * 改前痛点
 * --------
 * 1. 单列列表：4 个卷就要滚一屏半，批量操作与逐卷状态割裂；
 * 2. **没有直译旁路原因**：页面只给「未加速」，用户不知道为什么没命中，
 *    只能去翻驱动日志。驱动侧其实有原因码（RB2_IOCTL_VOLSTATUS），但桥接
 *    没有暴露 —— 所以本页用 GET_VOLUMES + GET_CONFIG **本地推导**，
 *    并在每张卡上明确写「本地推导」。
 *
 * 结构
 * ----
 *   顶部批量条（Tier 1）：全开数据卷 / 全停 / 刷新 / 开机策略
 *   2 列自适应网格（Tier 2 卡）：每卡 3 区见 VolumeCard.tsx
 *
 * 诚实边界（写在这里，避免下一个人再猜）
 * ----------------------------------
 * · 驱动**不按卷导出命中率**（RB_STATS 是全局累计），所以卡上画的是"方向
 *   可用性"而不是命中率；全局命中率只在页首出现一次，并注明不按卷拆分。
 * · 页文件/转储卷名单（驱动 CriticalLetters）没有进 GET_VOLUMES，
 *   无法在卡上标注"此卷含页文件"，因此不做这个徽标（宁缺不编）。
 * · L2 归属来自 rbfeatctl 的文本输出（rbfeatctl.c:309），没有结构化字段，
 *   解析失败就显示「L2 归属未提供」。
 */
export default function VolumesPage() {
  const transport = useDriverStore((s) => s.transport);
  const queryClient = useQueryClient();
  const navigate = useNavigate();
  const [actionError, setActionError] = useState<string | null>(null);
  const [busyLetter, setBusyLetter] = useState<string | null>(null);
  const [bulkBusy, setBulkBusy] = useState(false);

  /* 卷枚举由 App 级 StatsPoller（5s）轮询，本页只读观察 + 手动刷新 */
  const volumesQuery = useQuery<RbVolumeList>({
    queryKey: ['rb', 'volumes'],
    enabled: false,
    retry: 0,
  });

  /* 判定"为什么没命中"需要全局方向开关（Config.ReadCacheEnabled 等）。
   * 与设置页共用 ['rb','config'] 缓存键，避免两套真相；5s 轮询与设置页一致。 */
  const configQuery = useQuery<RbConfig>({
    queryKey: ['rb', 'config'],
    queryFn: async () => {
      const r = await transport.getConfig();
      if (!r.ok) throw new Error(r.error.message);
      return r.value;
    },
    refetchInterval: 5000,
    refetchIntervalInBackground: false,
    retry: 0,
  });
  const statsQuery = useQuery<RbStats>({ queryKey: ['rb', 'stats'], enabled: false, retry: 0 });

  /* L2 归属：一次性拉取（桥接每次都会 spawn rbfeatctl，绝不能跟着 5s 轮询跑）。
   * 解析失败返回 null，UI 显示「L2 归属未提供」——不猜盘符。 */
  const l2Query = useQuery<L2Config | null>({
    queryKey: ['rb', 'l2-owner'],
    queryFn: async () => {
      try {
        const res = await fetch('/rb/rbfeat', { signal: AbortSignal.timeout(8000) });
        if (!res.ok) return null;
        const data = (await res.json()) as { l2?: string };
        return parseL2Config(String(data.l2 ?? ''));
      } catch {
        return null;
      }
    },
    staleTime: Infinity,
    retry: 0,
  });
  const l2 = l2Query.data ?? null;

  async function runCommand(
    action: () => Promise<{ ok: boolean; error?: { message: string } }>,
    label: string,
    letter?: string,
  ) {
    setActionError(null);
    if (letter) setBusyLetter(letter);
    try {
      const result = await action();
      if (!result.ok) {
        setActionError(result.error?.message ?? '命令执行失败');
        toast('danger', `${label}失败`, result.error?.message ?? '未知错误');
        return false;
      }
      toast('ok', `${label}成功`, '驱动返回 Status=0');
      return true;
    } finally {
      if (letter) setBusyLetter(null);
    }
  }

  /* [240 ARCH-06] 空态自救援：直接调 GET_VOLUMES，而不是 invalidate 一个
   * enabled:false 的查询（它可能永远不会 refetch）；也绝不虚构盘符。 */
  async function refreshVolumes() {
    setActionError(null);
    try {
      const r = await transport.getVolumes();
      if (!r.ok) {
        setActionError(r.error.message);
        toast('danger', '卷枚举失败', r.error.message);
        return;
      }
      queryClient.setQueryData(['rb', 'volumes'], r.value);
      toast('ok', '卷枚举已刷新', `驱动返回 ${r.value.Count} 个卷`);
    } catch (e) {
      setActionError((e as Error).message);
    }
  }

  /* 全开：只对真实枚举到的、非系统、已绑定的数据卷批量热开启（写模式不动） */
  async function attachAllDataVolumes() {
    const candidates = selectAttachableDataVolumes(volumes);
    if (candidates.length === 0) {
      toast('warn', '无可挂载卷', '枚举到的卷均已加速、为系统卷或未绑定');
      return;
    }
    const labels = candidates.map((v) => `${v.Letter}:`).join('、');
    const okGo = await confirmDialog({
      title: '确认批量热开启？',
      body: `将对 ${labels} 启用块级读缓存（免重启，写模式保持「跟随全局」）。系统卷与引导卷已自动排除。`,
    });
    if (!okGo) return;
    setActionError(null);
    setBulkBusy(true);
    try {
      const r = await attachDataVolumesWithL1Profile(volumes, {
        attachVolume: (input) => transport.attachVolume(input),
      });
      if (!r.ok) {
        setActionError(r.error ?? '热开启失败');
        toast('danger', '热开启未完成', r.error ?? '未知错误');
      } else {
        toast('ok', '热开启成功', `已挂载 ${r.attachedLetters.join('、')}`);
      }
    } catch (e) {
      setActionError((e as Error).message);
    } finally {
      setBulkBusy(false);
      await queryClient.invalidateQueries({ queryKey: ['rb', 'volumes'] });
    }
  }

  /* 全停：逐个热停用（驱动侧会先刷脏）。串行、失败即停并报出失败盘符，
   * 因为 ATTACH_VOLUME 有内核副作用且传输层 retry:0，重试会放大风险。 */
  async function detachAll() {
    const mounted = volumes.filter((v) => v.Attached === 1);
    if (mounted.length === 0) {
      toast('warn', '没有加速中的卷', '当前所有卷都已是直通状态');
      return;
    }
    const labels = mounted.map((v) => `${v.Letter}:`).join('、');
    const okGo = await confirmDialog({
      title: `确认热停用全部 ${mounted.length} 个卷？`,
      body: `将先刷写 ${labels} 的脏数据再停用缓存。数据不受影响，停用期间读写直达磁盘。`,
      danger: true,
    });
    if (!okGo) return;
    setActionError(null);
    setBulkBusy(true);
    const done: string[] = [];
    try {
      for (const v of mounted) {
        const r = await transport.attachVolume({
          Letter: v.Letter,
          Attach: 0,
          ReadEnabled: 1,
          WriteEnabled: 1,
          WriteMode: RB_WRITEMODE.GLOBAL,
        });
        if (!r.ok) {
          toast('danger', '全停未完成', `${v.Letter}: ${r.error?.message ?? '未知错误'}`);
          setActionError(`${v.Letter}: ${r.error?.message ?? '未知错误'}`);
          return;
        }
        done.push(v.Letter);
      }
      toast('ok', '已全部热停用', done.join('、'));
    } finally {
      setBulkBusy(false);
      await queryClient.invalidateQueries({ queryKey: ['rb', 'volumes'] });
    }
  }

  async function toggleAttach(v: RbVolumeInfo) {
    const turningOn = v.Attached === 0;
    const label = turningOn ? '热开启' : '热停用';
    const detail = turningOn
      ? `将对卷 ${v.Letter}: 启用块级缓存（读缓存开启；写模式保持「${writemodeText(v.WriteMode)}」）。` +
        (v.IsSystem === 1 ? ' ⚠ 这是系统卷：仅手动开启、不进开机自动挂载；若选回写，掉电丢脏窗口自负。' : '')
      : `将先刷写卷 ${v.Letter}: 的脏数据再热停用缓存。`;
    if (!(await confirmDialog({ title: `确认${label}？`, body: detail, danger: !turningOn }))) return;
    const ok = await runCommand(
      () =>
        transport.attachVolume({
          Letter: v.Letter,
          Attach: turningOn ? 1 : 0,
          ReadEnabled: 1,
          WriteEnabled: 1,
          WriteMode: RB_WRITEMODE.GLOBAL,
        }),
      label,
      v.Letter,
    );
    if (ok) await queryClient.invalidateQueries({ queryKey: ['rb', 'volumes'] });
  }

  /** 读/写方向与写模式共用一条落点：SET_VOLUME 是整组提交的 */
  async function applyVolume(
    v: RbVolumeInfo,
    patch: Partial<Pick<RbVolumeInfo, 'ReadEnabled' | 'WriteEnabled' | 'WriteMode'>>,
  ) {
    const nextRead = patch.ReadEnabled ?? v.ReadEnabled;
    const nextWrite = patch.WriteEnabled ?? v.WriteEnabled;
    const nextMode = patch.WriteMode ?? v.WriteMode;
    const ok = await runCommand(
      () =>
        transport.setVolume({
          Letter: v.Letter,
          ReadEnabled: nextRead,
          WriteEnabled: nextWrite,
          WriteMode: nextMode,
        }),
      `卷 ${v.Letter}: 参数`,
      v.Letter,
    );
    if (ok) await queryClient.invalidateQueries({ queryKey: ['rb', 'volumes'] });
  }

  async function changeWriteMode(v: RbVolumeInfo, mode: RbWriteMode) {
    if (mode === v.WriteMode) return;
    const okGo = await confirmDialog({
      title: `确认将卷 ${v.Letter}: 的写模式切换为「${mode === RB_WRITEMODE.BACK ? '回写' : mode === RB_WRITEMODE.THROUGH ? '直写' : '跟随全局'}」？`,
      body:
        mode === RB_WRITEMODE.BACK
          ? '回写模式：写入先进缓存即完成，后台按节奏合并落盘，写延迟显著降低；异常断电时最近未落盘的少量数据可能丢失。'
          : mode === RB_WRITEMODE.THROUGH
            ? '直写模式：写入同时落盘，断电不丢数据。'
            : '跟随全局：使用设置页的全局写模式。',
      danger: mode === RB_WRITEMODE.BACK,
    });
    if (!okGo) return;
    await applyVolume(v, { WriteMode: mode });
  }

  /* 加速中的卷排前（组内按盘符）：列表顺序表达优先级 */
  const volumes = [...(volumesQuery.data?.Items ?? [])].sort(
    (a, b) => b.Attached - a.Attached || a.Letter.localeCompare(b.Letter),
  );
  const count = volumesQuery.data?.Count ?? 0;
  const attachedCount = volumes.filter((v) => v.Attached === 1).length;
  const cfg = configQuery.data
    ? {
        Enabled: configQuery.data.Enabled,
        ReadCacheEnabled: configQuery.data.ReadCacheEnabled,
        WriteCacheEnabled: configQuery.data.WriteCacheEnabled,
      }
    : null;
  const panic = statsQuery.data?.PanicActive === 1;
  const safeMode = statsQuery.data?.SafeMode === 1;
  /* 全局命中率只作参照：驱动不按卷拆分命中率 */
  const globalHit = statsQuery.data && statsQuery.data.ReadBytes > 0
    ? (statsQuery.data.ReadHitBytes / statsQuery.data.ReadBytes) * 100
    : null;

  return (
    <div className="flex flex-col gap-5">
      <PageHeader
        title="卷加速"
        desc="逐卷热开关、方向开关与写模式（5s 轮询）"
        actions={<Badge tone="neutral">枚举 {count} 卷</Badge>}
      />

      {/* ---------- 顶部批量条（Tier 1：悬浮指挥玻璃） ---------- */}
      <div className="rbc-tier-1 rbc-fade-up flex flex-wrap items-center gap-2 px-3 py-2">
        <Button
          tone="primary"
          disabled={bulkBusy || count === 0 || selectAttachableDataVolumes(volumes).length === 0}
          onClick={() => void attachAllDataVolumes()}
        >
          全开数据卷（{selectAttachableDataVolumes(volumes).length}）
        </Button>
        <Button tone="secondary" disabled={bulkBusy || attachedCount === 0} onClick={() => void detachAll()}>
          全停（{attachedCount}）
        </Button>
        <Button
          tone="ghost"
          icon={<Icons.refresh size={14} />}
          disabled={bulkBusy}
          onClick={() => void refreshVolumes()}
        >
          刷新
        </Button>
        <Button tone="ghost" icon={<Icons.sliders size={14} />} onClick={() => navigate('/settings#boot-policy')}>
          开机策略
        </Button>
        <span className="flex-1" />
        <span className="text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
          全局字节命中率 {globalHit === null ? '尚无读流量' : `${globalHit.toFixed(1)}%`} · 不按卷拆分
        </span>
      </div>

      <p className="rbc-fade-up text-sm" style={{ color: 'var(--rbc-text-secondary)' }}>
        {attachedCount > 0
          ? `${attachedCount} 个卷正在加速（共枚举 ${count} 卷）。逐卷可在卡片内切换热开关与读/写方向。`
          : count > 0
            ? `当前没有卷在加速（共枚举 ${count} 卷）。点「全开数据卷」或用单卡热开关接管，无需重启。`
            : '正在枚举卷…'}
      </p>

      {actionError && (
        <p role="alert" className="text-sm" style={{ color: 'var(--rbc-danger-fg)' }}>
          命令失败：{actionError}
        </p>
      )}

      {volumesQuery.isPending ? (
        <SkeletonCard rows={3} />
      ) : volumesQuery.isError && !volumesQuery.data ? (
        <p role="alert" className="text-sm" style={{ color: 'var(--rbc-danger-fg)' }}>
          卷枚举失败：{(volumesQuery.error as Error).message}
          <br />
          <span style={{ color: 'var(--rbc-text-secondary)' }}>
            驱动忙碌时属正常现象（回写刷脏期间控制通道排队），稍候会自动恢复；也可点上方「刷新」。
          </span>
        </p>
      ) : count === 0 ? (
        <EmptyState
          icon={<Icons.disk size={26} />}
          title="驱动未枚举到卷"
          body="驱动返回 0 个卷。请确认桥接以管理员权限运行且驱动已加载，再在管理员 PowerShell 7 执行 rbfeatctl.exe vols 核对枚举结果；本页不会虚构盘符。"
          action={
            <Button tone="secondary" icon={<Icons.refresh size={14} />} onClick={() => void refreshVolumes()}>
              重新枚举
            </Button>
          }
        />
      ) : (
        <div className="flex flex-col gap-3">
          <div data-testid="volume-grid" className="grid grid-cols-1 gap-3 lg:grid-cols-2">
            {volumes.map((v) => (
              <VolumeCard
                key={v.Letter}
                v={v}
                l2={l2Query.isSuccess ? l2 : null}
                verdict={deriveVolumeVerdict({ volume: v, cfg, panic, safeMode })}
                busy={busyLetter === v.Letter || bulkBusy}
                onToggle={() => void toggleAttach(v)}
                onRead={(on) => void applyVolume(v, { ReadEnabled: on ? 1 : 0 })}
                onWrite={(on) => void applyVolume(v, { WriteEnabled: on ? 1 : 0 })}
                onWriteMode={(m) => void changeWriteMode(v, m)}
              />
            ))}
          </div>

          <p className="rbc-section-note">
            旁路原因是本控制台按 GET_VOLUMES + GET_CONFIG <b>本地推导</b>的：驱动的权威原因码在
            RB2_IOCTL_VOLSTATUS（0x905）里，桥接尚未暴露该通道，所以卡片不会冒充「驱动回报」。
            另外，页文件/转储卷名单（驱动 CriticalLetters）也不在 GET_VOLUMES 中，本页无法标注
            「此卷含页文件」——缺数据就不画，避免误导。
          </p>
        </div>
      )}
    </div>
  );
}

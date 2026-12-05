import { useQuery } from '@tanstack/react-query';
import type { RbStats, RbVersion, RbVolumeList } from '@protocol/types';
import { useDriverStore } from '@state/driver-store';
import StateBar from '@components/StateBar';
import StripeMatrix from '@components/StripeMatrix';
import { Badge, Button, Donut, PageHeader, Skeleton, SkeletonCard } from '@components/ui';
import { deriveRunState, hitRateBytes, hitRateCount, type RunTone } from './run-state';
import { AnimatedMB, BudgetGauge, EnvSummary, KpiTile, LatencyTable } from './status-panels';

const MB = 1024 * 1024;
const GB = 1024 * 1024 * 1024;

const TONE_TO_BADGE: Record<RunTone, 'ok' | 'warn' | 'danger' | 'neutral'> = {
  ok: 'ok',
  warn: 'warn',
  danger: 'danger',
  neutral: 'neutral',
};

/**
 * 状态页 —— 三段驾驶舱（2026-11-21 重构）
 *
 * 为什么再改一次结构
 * ----------------
 * 上一版（2026-11-12 四段式）解决了「驱动版本卡抢首屏」，但仍是**平铺的段落
 * 流**：价值 / 形状 / 延迟 / 环境四段等高等重，读者要滚完才知道此刻到底
 * 有没有收益。本版改为驾驶舱：
 *
 *   首屏（12 栅格）  左 4 栏：命中率环形仪 + 一句话真实运行态 + 四段状态条
 *                    右 8 栏：2×3 核心 KPI（数据背板，Tier 3，不做二次折射）
 *   中段（6+6 双栏） 左：L1 动态内存预算水位条（+ 分片形状）
 *                    右：P50/P95/P99 延迟分布
 *   底段（可折叠）   环境摘要：构建/签名/协议；桥接未暴露的通道显式写「未提供」
 *
 * 纪律
 * ----
 * 1. **Status-First**：熔断/安全模式/总开关/未接管/未吸收 五类异常各自有
 *    专属结论句，由 `run-state.ts` 的纯函数产出，并有单测钉死。
 * 2. **不编造收益**：`CurBytes === 0 && WbBytes === 0` 时一律说「没有缓存收益」，
 *    命中率必须标注为「历史累计计数器」。本机实测正是这个组合（读命中
 *    47.78%，但占用 0 MB、回写 0 MB），所以这条分支不是假想。
 * 3. **不编造数据**：延迟分位来自驱动 log2 直方图（rbctl.c:RbLatPercentile），
 *    0 = 无样本，显示「—」而不是 0µs；DeploySeq/关机态/映像哈希在桥接层
 *    没有通道，显示「未提供」并说明缺哪个 IOCTL，绝不猜字段名。
 * 4. **视觉三层分级**：本页只用 Tier 2（叙事容器）与 Tier 3（数据背板），
 *    Tier 2 内部不再叠 backdrop-filter（见 styles/tiers.css 的守卫）。
 */
export default function StatusPage() {
  const phase = useDriverStore((s) => s.phase);
  const transport = useDriverStore((s) => s.transport);

  const versionQuery = useQuery<RbVersion>({
    queryKey: ['rb', 'version'],
    queryFn: async () => {
      const r = await transport.getVersion();
      if (!r.ok) throw new Error(r.error.message);
      return r.value;
    },
    refetchInterval: 30000,
    retry: 1,
  });

  /* 统计与卷枚举都由 App 级 StatsPoller（1s / 5s）轮询，本页只读观察。
   * enabled:false 的查询不会自己发请求，但会随缓存键拿到最新数据。 */
  const statsQuery = useQuery<RbStats>({ queryKey: ['rb', 'stats'], enabled: false, retry: 0 });
  const volumesQuery = useQuery<RbVolumeList>({ queryKey: ['rb', 'volumes'], enabled: false, retry: 0 });

  const mounted = (volumesQuery.data?.Items ?? []).filter((v) => v.Attached === 1).length;
  const totalVolumes = volumesQuery.data?.Count ?? null;

  if (statsQuery.isPending) {
    return (
      <div className="flex flex-col gap-4" aria-busy>
        <SkeletonCard rows={2} />
        <div className="grid grid-cols-4 gap-3">
          {[0, 1, 2, 3].map((i) => (
            <div key={i} className="rbc-card !p-3">
              <Skeleton w={'55%'} h={10} />
              <div className="h-2" />
              <Skeleton w={'40%'} h={22} />
            </div>
          ))}
        </div>
      </div>
    );
  }

  if (statsQuery.isError) {
    return (
      <div
        role="alert"
        className="rbc-card flex flex-col items-start gap-2 p-5"
        style={{ borderColor: 'var(--rbc-danger-border)' }}
      >
        <div className="text-sm" style={{ color: 'var(--rbc-danger-fg)' }}>
          统计读取失败
        </div>
        <div className="text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
          {(statsQuery.error as Error).message}
        </div>
      </div>
    );
  }

  const stats = statsQuery.data;
  const run = deriveRunState({ stats, mountedVolumes: mounted, totalVolumes });
  const hitBytes = hitRateBytes(stats);
  const hitCount = hitRateCount(stats);
  const panicking = stats.PanicActive === 1;

  return (
    <div className="flex flex-col gap-5">
      <PageHeader
        title="运行状态"
        desc="缓存实时状态与健康监控（每 1s 采样，后台标签页自动暂停）"
        actions={
          <div className="flex items-center gap-2">
            <Badge tone={TONE_TO_BADGE[run.tone]}>{run.badge}</Badge>
            <Button
              tone="ghost"
              ariaLabel="导出运行状态快照 JSON"
              onClick={() => {
                const snap = {
                  exportedAt: new Date().toISOString(),
                  phase,
                  version: versionQuery.data ?? null,
                  stats,
                  volumes: volumesQuery.data ?? null,
                  hitRateBytes: hitBytes,
                  hitRateCount: hitCount,
                };
                const blob = new Blob([JSON.stringify(snap, null, 2)], { type: 'application/json' });
                const url = URL.createObjectURL(blob);
                const a = document.createElement('a');
                a.href = url;
                a.download = `rbc-status-${Date.now()}.json`;
                a.click();
                URL.revokeObjectURL(url);
              }}
            >
              导出快照
            </Button>
          </div>
        }
      />

      {/* 熔断告警独立成条：异常高于一切，不塞进任何卡片里 */}
      {panicking && (
        <div
          role="alert"
          className="rbc-tier-1 rbc-fade-up px-4 py-3 text-sm"
          style={{ background: 'var(--rbc-warning-bg)', border: '1px solid var(--rbc-warning-border)', color: 'var(--rbc-warning-fg)' }}
        >
          {run.headline}
        </div>
      )}

      {/* ================= 首屏 ================= */}
      <div className="grid grid-cols-12 gap-4">
        {/* 左 4 栏：环形仪 + 一句话运行态 */}
        <section
          data-testid="status-hero"
          aria-label="运行态结论"
          className="rbc-tier-2 rbc-fade-up col-span-12 flex flex-col items-center gap-3 p-4 lg:col-span-4"
        >
          <Donut
            percent={hitBytes}
            label="字节命中率"
            sub={hitBytes === null ? '尚无读流量' : hitCount === null ? undefined : `次数 ${hitCount.toFixed(1)}%`}
          />
          <div className="w-full">
            <p
              data-testid="status-verdict"
              className="text-sm font-medium leading-snug"
              style={{ color: 'var(--rbc-text-primary)' }}
            >
              {run.headline}
            </p>
            <p className="mt-1 text-xs leading-relaxed" style={{ color: 'var(--rbc-text-tertiary)' }}>
              {run.detail}
            </p>
          </div>
          <StateBar
            phase={phase}
            enabled={stats.Enabled === 1}
            panic={stats.PanicActive === 1}
            safeMode={stats.SafeMode === 1}
          />
        </section>

        {/* 右 8 栏：2×3 核心 KPI（Tier 3 数据背板，不再叠折射） */}
        <div
          data-testid="kpi-grid"
          className="col-span-12 grid grid-cols-1 content-start gap-2.5 sm:grid-cols-2 lg:col-span-8 xl:grid-cols-3"
        >
          <KpiTile
            label="累计省下磁盘读"
            value={<AnimatedMB bytes={stats.ReadHitBytes} />}
            unit="MB"
            hint={`命中读 ${stats.ReadHit.toLocaleString('zh-CN')} 次 / 共 ${stats.ReadReq.toLocaleString('zh-CN')} 次`}
          />
          <KpiTile
            label="次数命中率"
            value={hitCount === null ? '—' : hitCount.toFixed(2)}
            unit={hitCount === null ? '' : '%'}
            hint="次数口径；环形仪用字节口径，两者不等是正常的"
          />
          <KpiTile
            label="当前缓存占用"
            value={<AnimatedMB bytes={stats.CurBytes} />}
            unit="MB"
            hint={`生效上限 ${stats.EffectiveCacheMB} MB`}
          />
          <KpiTile
            label="脏数据（待回写）"
            value={<AnimatedMB bytes={stats.DirtyBytes} />}
            unit="MB"
            hint={`峰值占用 ${(stats.PeakBytes / MB).toFixed(1)} MB`}
          />
          <KpiTile
            label="回写落盘"
            value={<AnimatedMB bytes={stats.WbBytes} />}
            unit="MB"
            hint={`回写 ${stats.WbFlush.toLocaleString('zh-CN')} 次 · TRIM ${stats.TrimCount.toLocaleString('zh-CN')} 次`}
          />
          <KpiTile
            label="累计读流量"
            value={(stats.ReadBytes / GB).toFixed(2)}
            unit="GB"
            hint={`写 ${(stats.WriteBytes / GB).toFixed(2)} GB · 驱逐 ${(stats.EvictBytes / GB).toFixed(2)} GB`}
          />
        </div>
      </div>

      {/* ================= 中段 6+6 ================= */}
      <div className="grid grid-cols-12 gap-4">
        {/* 左：L1 动态内存预算水位 */}
        <section
          data-testid="status-budget"
          aria-label="L1 动态内存预算"
          className="rbc-tier-2 rbc-fade-up col-span-12 flex flex-col gap-3 p-4 lg:col-span-6"
        >
          <div className="flex items-baseline justify-between gap-3">
            <span className="rbc-kicker">L1 · 动态内存预算</span>
            <span className="rbc-section-note">占用 / 生效上限</span>
          </div>
          <BudgetGauge stats={stats} />
          <div className="rbc-tier-3 p-3">
            <StripeMatrix read={stats.StripeRead ?? []} write={stats.StripeWrite ?? []} count={stats.StripeCount || 64} />
          </div>
        </section>

        {/* 右：P50/P95/P99 延迟分布 */}
        <section
          data-testid="status-latency"
          aria-label="读延迟分位分布"
          className="rbc-tier-2 rbc-fade-up col-span-12 flex flex-col gap-3 p-4 lg:col-span-6"
        >
          <div className="flex items-baseline justify-between gap-3">
            <span className="rbc-kicker">延迟 · 命中 vs 下盘</span>
            <span className="rbc-section-note">EWMA + 分位（µs）</span>
          </div>
          <LatencyTable stats={stats} />
        </section>
      </div>

      {/* ================= 底段：可折叠环境摘要 ================= */}
      <details data-testid="status-env" className="rbc-tier-2 rbc-fade-up px-4 py-3">
        <summary
          className="cursor-pointer select-none text-xs"
          style={{ color: 'var(--rbc-text-secondary)' }}
        >
          环境摘要 · 构建 / 签名 / 部署通道（点开查看）
        </summary>
        <div className="mt-3">
          <EnvSummary v={versionQuery.data} />
        </div>
      </details>
    </div>
  );
}

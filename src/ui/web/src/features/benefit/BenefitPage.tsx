import { useState, type ReactNode } from 'react';
import { useQuery } from '@tanstack/react-query';
import type { RbStats } from '@protocol/types';
import { getStatsHistory, hasReadTraffic, hasWriteTraffic, type StatsSample } from '@state/stats-history';
import { AnimatedValue, Badge, Button, Icons, PageHeader } from '@components/ui';
import { Chart, ChartEmpty, DualBarCompare, ReadHeatmap } from './benefit-charts';
import { deriveBenefitVerdict, fmtMB, fmtTime, hitRatePct } from './benefit-facts';
import { timeOffsets } from './trend-model';

/**
 * 收益页 —— "攒了多少、怎么变的"。
 *
 * 版式（2026-11-21）：
 *   首屏 5 + 7 —— 左 Tier 2 叙事玻璃放**一个主数字**（命中免下盘 MB）与一句话结论；
 *                 右三块 Tier 3 背板放累计读流量 / 字节命中率 / 命中读次数。
 *   中段相邻采样对比条（Tier 3）。
 *   趋势：命中率曲线常驻；读吞吐对比与写吞吐收进 `<details>`（Progressive
 *         Disclosure）—— 命中率是结论，吞吐是解释，不该抢首屏。
 *   形状：64 分片读热力（Tier 3）。
 *   脚注：口径纪律。
 *
 * 三层归属：图表与数字背板一律 Tier 3（低折射、文字无畸变）；只有首屏结论是
 * Tier 2，且**内部不再叠任何 backdrop-filter**（tiers.css 有双重模糊守卫）。
 *
 * 诚实性：四种形态分开说 —— 没取到 / 没读流量 / 零命中 / 有收益，
 * 见 benefit-facts.ts。空态逐图位渲染，不画 0 曲线冒充收益。
 */

function Kpi({
  label,
  value,
  hint,
  tone,
}: {
  label: string;
  value: ReactNode;
  hint?: string;
  tone?: 'ok' | undefined;
}) {
  return (
    <div className="rbc-tier-3 p-3" data-testid="benefit-kpi">
      <div className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
        {label}
      </div>
      <div
        className="mt-1 font-mono text-xl"
        style={{ color: tone === 'ok' ? 'var(--rbc-success-fg)' : 'var(--rbc-text-primary)' }}
      >
        {value}
      </div>
      {hint && (
        <div className="mt-0.5 font-mono text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
          {hint}
        </div>
      )}
    </div>
  );
}

export default function BenefitPage() {
  const [showThroughput, setShowThroughput] = useState(false);
  const statsQuery = useQuery<RbStats>({
    queryKey: ['rb', 'stats'], enabled: false, retry: 0,
    // Identical counters still add an idle interval to the rolling history.
    notifyOnChangeProps: ['data', 'dataUpdatedAt'],
  });
  const stats: RbStats | undefined = statsQuery.data;
  const history = getStatsHistory();
  const traffic = hasReadTraffic();
  const writeTraffic = showThroughput && hasWriteTraffic();

  const hitRate = hitRatePct(stats);
  const verdict = deriveBenefitVerdict(stats);

  const offsets = traffic || writeTraffic ? timeOffsets(history) : [];
  const times = offsets.map((_, i) => {
    const t = history[i]!.t;
    return fmtTime(t) + '.' + String(t % 1000).padStart(3, '0');
  });

  // A write-only interval must not replace the most recent read distribution.
  let lastActive: StatsSample | undefined;
  for (let i = history.length - 1; i >= 0; i--) {
    if (history[i]?.stripeRate.some((v) => v > 0)) {
      lastActive = history[i];
      break;
    }
  }
  const lastSample = history[history.length - 1];

  return (
    <div className="flex flex-col gap-6">
      <PageHeader
        title="缓存收益"
        desc="查看命中率、吞吐和分片热度。速率按相邻采样的实际间隔计算。"
        actions={
          <div className="flex items-center gap-2">
            <Badge tone={verdict.tone}>{verdict.badge}</Badge>
            <Button
              tone="ghost"
              ariaLabel="导出收益采样 CSV"
              icon={<Icons.download size={14} />}
              disabled={history.length === 0}
              onClick={() => {
                const header = '时间,缓存命中_MBps,磁盘直读_MBps,写入_MBps,间隔_ms\n';
                const rows = history.map((s) =>
                  `${new Date(s.t).toISOString()},${s.hitMBps.toFixed(2)},${s.diskMBps.toFixed(2)},${s.writeMBps.toFixed(2)},${s.intervalMs ?? ''}`
                ).join('\n');
                const blob = new Blob(['\uFEFF' + header + rows], { type: 'text/csv;charset=utf-8' });
                const url = URL.createObjectURL(blob);
                const a = document.createElement('a');
                a.href = url;
                a.download = `rbc-benefit-${Date.now()}.csv`;
                a.click();
                URL.revokeObjectURL(url);
              }}
            >
              导出 CSV
            </Button>
          </div>
        }
      />

      {/* 首屏：左结论 + 主数字，右三块 KPI */}
      <section className="grid grid-cols-1 gap-4 lg:grid-cols-12" data-testid="benefit-hero-row">
        <div className="rbc-tier-2 p-5 lg:col-span-5" data-testid="benefit-hero">
          <div className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
            命中免下盘（本次开机累计）
          </div>
          <div className="mt-1 flex items-baseline gap-2">
            <span className="font-mono text-4xl" style={{ color: 'var(--rbc-text-primary)' }}>
              {stats ? fmtMB(stats.ReadHitBytes) : '—'}
            </span>
            <span className="text-sm" style={{ color: 'var(--rbc-text-secondary)' }}>
              MB
            </span>
          </div>
          <p className="mt-3 text-sm leading-relaxed" style={{ color: 'var(--rbc-text-primary)' }}>
            {verdict.headline}
          </p>
          <p className="mt-2 text-xs leading-relaxed" style={{ color: 'var(--rbc-text-secondary)' }}>
            {verdict.detail}
          </p>
          <p className="mt-3 font-mono text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
            字节命中率 {hitRate === null ? '—（无读流量）' : `${hitRate.toFixed(1)}%`}
            {stats ? ` · 命中 ${stats.ReadHit.toLocaleString('zh-CN')} 次` : ''}
          </p>
        </div>

        <div className="grid grid-cols-1 gap-3 sm:grid-cols-3 lg:col-span-7" data-testid="benefit-kpis">
          <Kpi
            label="累计读流量"
            value={stats ? <AnimatedValue value={stats.ReadBytes / 1048576} format={(n) => n.toFixed(1)} /> : '—'}
            hint="MB"
          />
          <Kpi
            label="字节命中率"
            value={hitRate === null ? '—' : `${hitRate.toFixed(1)}%`}
            hint={hitRate === null ? '尚无读流量' : '按字节，非按次数'}
          />
          <Kpi
            label="命中读次数"
            value={stats ? stats.ReadHit.toLocaleString('zh-CN') : '—'}
            hint="次"
          />
        </div>
      </section>

      {/* 最新采样对比 */}
      <section className="rbc-tier-3 p-4" data-testid="benefit-sample">
        <div
          className="mb-2 flex items-baseline justify-between text-xs"
          style={{ color: 'var(--rbc-text-secondary)' }}
        >
          <span>{lastSample?.intervalMs ? `最近 ${Math.round(lastSample.intervalMs)} ms` : '等待下一次采样'}</span>
          <span style={{ color: 'var(--rbc-text-tertiary)' }}>
            {lastSample ? fmtTime(lastSample.t) : '尚未采样'}
          </span>
        </div>
        {lastSample?.intervalMs && <DualBarCompare
          hitMBps={lastSample?.hitMBps ?? 0}
          diskMBps={lastSample?.diskMBps ?? 0}
          writeMBps={lastSample?.writeMBps ?? 0}
        />}
        {stats && stats.CacheReadLatP50Us > 0 && stats.DiskReadLatP50Us > 0 && (
          <div className="mt-3 flex flex-wrap items-center gap-4 pt-2 text-xs font-mono" style={{ borderTop: '1px solid var(--rbc-border)', color: 'var(--rbc-text-secondary)' }}>
            <span>P50 延迟: 缓存 {stats.CacheReadLatP50Us}µs vs 磁盘 {stats.DiskReadLatP50Us}µs ({(stats.DiskReadLatP50Us / stats.CacheReadLatP50Us).toFixed(1)}x 加速)</span>
            {stats.CacheReadLatP95Us > 0 && stats.DiskReadLatP95Us > 0 && (
              <span>P95 延迟: 缓存 {stats.CacheReadLatP95Us}µs vs 磁盘 {stats.DiskReadLatP95Us}µs</span>
            )}
          </div>
        )}
      </section>

      {/* 趋势：命中率常驻，吞吐细节折叠 */}
      <section className="rbc-section">
        <div className="rbc-section-head">
          <span className="rbc-kicker">趋势 · 2 分钟滚动窗口</span>
          <span className="rbc-section-note">无流量区间断线，不以 0 填充</span>
        </div>
        <div className="flex flex-col gap-3">
          <div className="rbc-tier-3 p-4" data-testid="benefit-trend">
            <div className="mb-2 flex items-baseline justify-between">
              <span className="text-sm font-medium" style={{ color: 'var(--rbc-text-primary)' }}>
                字节命中率趋势
              </span>
              <span className="font-mono text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
                {lastSample?.hitRate == null ? '—' : `当前 ${lastSample.hitRate.toFixed(1)}%`}
              </span>
            </div>
            {traffic ? (
              <Chart
                label="字节命中率趋势折线图"
                height={200}
                percent times={times} offsets={offsets}
                series={[{ label: '命中率', data: history.map(s => s.hitRate), color: 'var(--rbc-chart-1)' }]}
              />
            ) : (
              <ChartEmpty>
                近两分钟暂无可计算命中率的读采样。
              </ChartEmpty>
            )}
          </div>

          <details className="rbc-tier-3 p-4" data-testid="benefit-more"
            onToggle={(event) => setShowThroughput(event.currentTarget.open)}>
            <summary
              className="flex cursor-pointer items-baseline justify-between text-sm"
              style={{ color: 'var(--rbc-text-primary)' }}
            >
              <span>更多趋势：读吞吐对比 / 写吞吐</span>
              <span className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
                命中率是结论，吞吐是解释
              </span>
            </summary>
            {showThroughput && <div className="mt-3 flex flex-col gap-4">
              <div>
                <div className="mb-1 text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
                  读吞吐对比：命中 vs 下盘（MB/s）
                </div>
                {traffic ? (
                  <Chart
                    label="命中读与下盘读吞吐对比折线图"
                    height={220}
                    times={times} offsets={offsets}
                    series={[
                      { label: '命中读', data: history.map(s => s.hitRate === null ? null : s.hitMBps), color: 'var(--rbc-chart-1)' },
                      { label: '下盘读', data: history.map(s => s.hitRate === null ? null : s.diskMBps), color: 'var(--rbc-chart-2)' },
                    ]}
                  />
                ) : (
                  <ChartEmpty>
                    尚无读流量：两条曲线分别是「命中就直接返回的字节速率」与「仍然不得不下盘的速率」，
                    二者的面积比就是命中率曲线的另一种读法。
                  </ChartEmpty>
                )}
              </div>

              <div>
                <div className="mb-1 text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
                  写吞吐（MB/s）：总写 vs 进缓存
                </div>
                {writeTraffic ? (
                  <Chart
                    label="写吞吐折线图：总写与进缓存"
                    height={180}
                    times={times} offsets={offsets}
                    series={[
                      { label: '总写', data: history.map(s => s.intervalMs && s.writeMBps > 0 ? s.writeMBps : null), color: 'var(--rbc-chart-2)' },
                      { label: '进缓存', data: history.map(s => s.intervalMs && s.writeMBps > 0 ? s.cachedWriteMBps : null), color: 'var(--rbc-chart-1)' },
                    ]}
                  />
                ) : (
                  <ChartEmpty>
                    尚无写流量。直写模式下「进缓存」恒为 0 是诚实值（写直落盘），
                    回写模式写缓存标脏即计。
                  </ChartEmpty>
                )}
              </div>
            </div>}
          </details>
        </div>
      </section>

      {/* 形状：热力说明"活是什么形状的"——是否偏斜、有没有冷分片 */}
      <section className="rbc-section">
        <div className="rbc-section-head">
          <span className="rbc-kicker">形状 · 分片读热力</span>
          <span className="rbc-section-note">64 分片 × 最近活跃采样，颜色 = 该分片的读速率</span>
        </div>
        <div className="rbc-tier-3 p-4" data-testid="benefit-heat">
          <div className="mb-1 text-sm font-medium" style={{ color: 'var(--rbc-text-primary)' }}>
            读速率分布（MB/s）
          </div>
          {lastActive ? (
            <ReadHeatmap rates={lastActive.stripeRate} time={fmtTime(lastActive.t)} />
          ) : (
            <ChartEmpty>
              近两分钟暂无分片读流量。
            </ChartEmpty>
          )}
          <p className="mt-2 text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
            冷热只反映<span style={{ color: 'var(--rbc-text-secondary)' }}>读</span>速率；
            写速率与累计计数见状态页分片矩阵（那里用颜色 + 高度双通道编码，色盲可辨）。
          </p>
        </div>
      </section>

      <p className="rbc-section-note" data-testid="benefit-caveat">
        命中率按字节计算。直接打开收益页时，首段采样间隔约为 250 ms，之后通常按 1s 采样差值计算速率。
        计数器回退时记 0 不记负，并重新采样。延迟、缓存占用和上限可在状态页查看。
      </p>
    </div>
  );
}

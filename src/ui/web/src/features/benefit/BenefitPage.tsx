import type { ReactNode } from 'react';
import { useQuery } from '@tanstack/react-query';
import type { RbStats } from '@protocol/types';
import { getStatsHistory, hasReadTraffic, hasWriteTraffic, type StatsSample } from '@state/stats-history';
import { AnimatedValue, Badge, Button, Icons, PageHeader } from '@components/ui';
import { axisOf, Chart, ChartEmpty, DualBarCompare, heatRange, tok } from './benefit-charts';
import { deriveBenefitVerdict, fmtMB, fmtTime, hitRatePct } from './benefit-facts';

/**
 * 收益页 —— "攒了多少、怎么变的"。
 *
 * 版式（2026-11-21）：
 *   首屏 5 + 7 —— 左 Tier 2 叙事玻璃放**一个主数字**（命中免下盘 MB）与一句话结论；
 *                 右三块 Tier 3 背板放累计读流量 / 字节命中率 / 命中读次数。
 *   中段 1s 采样对比条（Tier 3）。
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
  const statsQuery = useQuery<RbStats>({ queryKey: ['rb', 'stats'], enabled: false, retry: 0 });
  const stats: RbStats | undefined = statsQuery.data;
  const history = getStatsHistory();
  const traffic = hasReadTraffic();
  const writeTraffic = hasWriteTraffic();

  const hitRate = hitRatePct(stats);
  const verdict = deriveBenefitVerdict(stats);

  const hitSeries = history.map((s) => [fmtTime(s.t), s.hitRate]);
  const rateSeries = history.map((s) => [fmtTime(s.t), s.hitMBps, s.diskMBps]);

  // 分片热力：取最近一个有流量的采样（StripeRead 累计差值 → 8×8 网格）
  const lastActive: StatsSample | undefined = [...history]
    .reverse()
    .find((s) => s.stripeRate.some((v) => v > 0) || s.stripeWriteRate.some((v) => v > 0));
  const heatData: Array<[number, number, number]> = [];
  if (lastActive) {
    lastActive.stripeRate.forEach((v, i) => {
      const safeVal = Number.isFinite(v) ? Number(v.toFixed(2)) : 0;
      heatData.push([Math.floor(i / 8), i % 8, Number.isFinite(safeVal) ? safeVal : 0]);
    });
  }
  const heatMax = heatData.length ? Math.max(...heatData.map((d) => d[2])) : 1;

  const lastSample = history[history.length - 1];

  return (
    <div className="flex flex-col gap-6">
      <PageHeader
        title="缓存收益"
        desc="命中率 / 吞吐 / 分片热力——一切曲线来自 1s 真实采样差值，空态不画假图"
        actions={
          <div className="flex items-center gap-2">
            <Badge tone={verdict.tone}>{verdict.badge}</Badge>
            <Button
              tone="ghost"
              ariaLabel="导出收益采样 CSV"
              icon={<Icons.download size={14} />}
              disabled={history.length === 0}
              onClick={() => {
                const header = '时间,缓存命中_MBps,磁盘直读_MBps,写入_MBps\n';
                const rows = history.map((s) =>
                  `${new Date(s.t).toISOString()},${s.hitMBps.toFixed(2)},${s.diskMBps.toFixed(2)},${s.writeMBps.toFixed(2)}`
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

      {/* 最新 1s 采样对比：三条水平条 */}
      <section className="rbc-tier-3 p-4" data-testid="benefit-sample">
        <div
          className="mb-2 flex items-baseline justify-between text-xs"
          style={{ color: 'var(--rbc-text-secondary)' }}
        >
          <span>最新 1s 采样对比</span>
          <span style={{ color: 'var(--rbc-text-tertiary)' }}>
            {lastSample ? fmtTime(lastSample.t) : '尚未采样'}
          </span>
        </div>
        <DualBarCompare
          hitMBps={lastSample?.hitMBps ?? 0}
          diskMBps={lastSample?.diskMBps ?? 0}
          writeMBps={lastSample?.writeMBps ?? 0}
        />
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
                {hitRate === null ? '—' : `当前 ${hitRate.toFixed(1)}%`}
              </span>
            </div>
            {traffic ? (
              <Chart
                label="字节命中率趋势折线图"
                height={200}
                option={{
                  grid: { left: 48, right: 16, top: 16, bottom: 52 },
                  dataZoom: [
                    { type: 'inside' },
                    { type: 'slider', height: 16, bottom: 8 },
                  ],
                  xAxis: { type: 'category', data: hitSeries.map((d) => d[0]), ...axisOf() },
                  yAxis: { type: 'value', max: 100, ...axisOf() },
                  series: [
                    {
                      type: 'line',
                      data: hitSeries.map((d) => d[1]),
                      connectNulls: false, // 无流量区间断线，不画 0 冒充
                      showSymbol: false,
                      lineStyle: { color: tok('--rbc-chart-1') },
                      /* [2026-11-21] 原来这里带十六进制兜底，而且把 alpha 写在了
                         首位（8 位色值顺序写反），兜底一旦生效就是一块不透明深蓝。
                         现已统一改为只读令牌、读不到就不指定，不再有兜底色字面量。 */
                      areaStyle: { color: tok('--rbc-chart-area-fill') },
                    },
                  ],
                }}
              />
            ) : (
              <ChartEmpty>
                尚无读流量：命中率曲线会在挂载卷并产生读 I/O 后出现。
                空窗口不画 0 曲线冒充收益。
              </ChartEmpty>
            )}
          </div>

          <details className="rbc-tier-3 p-4" data-testid="benefit-more">
            <summary
              className="flex cursor-pointer items-baseline justify-between text-sm"
              style={{ color: 'var(--rbc-text-primary)' }}
            >
              <span>更多趋势：读吞吐对比 / 写吞吐</span>
              <span className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
                命中率是结论，吞吐是解释
              </span>
            </summary>
            <div className="mt-3 flex flex-col gap-4">
              <div>
                <div className="mb-1 text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
                  读吞吐对比：命中 vs 下盘（MB/s）
                </div>
                {traffic ? (
                  <Chart
                    label="命中读与下盘读吞吐对比折线图"
                    height={220}
                    option={{
                      grid: { left: 48, right: 16, top: 32, bottom: 28 },
                      legend: {
                        top: 0,
                        textStyle: { color: tok('--rbc-chart-axis-text') },
                      },
                      xAxis: { type: 'category', data: rateSeries.map((d) => d[0]), ...axisOf() },
                      yAxis: { type: 'value', ...axisOf() },
                      series: [
                        {
                          name: '命中读',
                          type: 'line',
                          data: rateSeries.map((d) => d[1]),
                          showSymbol: false,
                          lineStyle: { color: tok('--rbc-chart-1') },
                        },
                        {
                          name: '下盘读',
                          type: 'line',
                          data: rateSeries.map((d) => d[2]),
                          showSymbol: false,
                          lineStyle: { color: tok('--rbc-chart-2') },
                        },
                      ],
                    }}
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
                    option={{
                      grid: { left: 48, right: 16, top: 32, bottom: 28 },
                      legend: {
                        top: 0,
                        textStyle: { color: tok('--rbc-chart-axis-text') },
                      },
                      xAxis: {
                        type: 'category',
                        data: history.map((s) => fmtTime(s.t)),
                        ...axisOf(),
                      },
                      yAxis: { type: 'value', ...axisOf() },
                      series: [
                        {
                          name: '总写',
                          type: 'line',
                          data: history.map((s) => (Number.isFinite(s.writeMBps) ? Math.round(s.writeMBps * 100) / 100 : 0)),
                          showSymbol: false,
                          lineStyle: { color: tok('--rbc-chart-2') },
                        },
                        {
                          name: '进缓存',
                          type: 'line',
                          data: history.map((s) => (Number.isFinite(s.cachedWriteMBps) ? Math.round(s.cachedWriteMBps * 100) / 100 : 0)),
                          showSymbol: false,
                          lineStyle: { color: tok('--rbc-chart-1') },
                        },
                      ],
                    }}
                  />
                ) : (
                  <ChartEmpty>
                    尚无写流量。直写模式下「进缓存」恒为 0 是诚实值（写直落盘），
                    回写模式写缓存标脏即计。
                  </ChartEmpty>
                )}
              </div>
            </div>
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
            <Chart
              label="64 分片读速率热力图，8×8 网格"
              height={200}
              option={{
                grid: { left: 16, right: 64, top: 8, bottom: 24 },
                tooltip: { show: true },
                visualMap: {
                  min: 0,
                  max: heatMax,
                  calculable: false,
                  orient: 'vertical',
                  right: 0,
                  top: 'center',
                  // 三项令牌都取到才指定色阶；缺项整体不指定，交给 echarts 默认
                  ...(heatRange() ? { inRange: { color: heatRange()! } } : {}),
                  textStyle: { color: tok('--rbc-chart-axis-text') },
                },
                xAxis: { type: 'category', show: false },
                yAxis: { type: 'category', show: false },
                series: [
                  {
                    type: 'heatmap',
                    data: heatData,
                    label: { show: false },
                  },
                ],
              }}
            />
          ) : (
            <ChartEmpty>
              还没有分片活跃采样。热力取「最近一次有流量的 1s 采样」——
              全零时不画一张全冷的假矩阵，以免被读成"缓存分配严重偏斜"。
            </ChartEmpty>
          )}
          <p className="mt-2 text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
            冷热只反映<span style={{ color: 'var(--rbc-text-secondary)' }}>读</span>速率；
            写速率与累计计数见状态页分片矩阵（那里用颜色 + 高度双通道编码，色盲可辨）。
          </p>
        </div>
      </section>

      <p className="rbc-section-note" data-testid="benefit-caveat">
        口径：字节命中率以字节为准（与驱动统计一致）；吞吐/热力为 1s 采样差值，
        计数器回退（驱动重启）记 0 不记负；延迟明细见状态页。缓存占用率与生效上限同样在状态页，
        本页只谈收益与趋势，避免两页重复。
      </p>
    </div>
  );
}

/**
 * 状态页的展示面板（从 StatusPage.tsx 拆出，2026-11-21）。
 *
 * 拆分理由：页面文件只做布局与数据选择，面板只接收算好的 props。
 * 这样「三段驾驶舱」的结构在 StatusPage.tsx 里可以一眼读完，而
 * 水位条/延迟表/环境摘要这类"有自己口径说明"的组件各自独立可测。
 *
 * 这些组件全部落在 Tier 2 卡片**内部**，因此一律使用 Tier 3 背板
 * （`.rbc-tier-3`：不透明、无 backdrop-filter、无 text-shadow）——
 * 在 Tier 2 上再叠玻璃就是双重模糊，文字会糊，见 styles/tiers.css。
 */

import type { ReactNode } from 'react';
import type { RbStats, RbVersion } from '@protocol/types';
import { AnimatedValue } from '@components/ui';

/** 单位换算：与驱动统计口径一致（1 MB = 1024*1024 B） */
const MB = 1024 * 1024;

/** 驱动侧压力档位：core/cache.h:66-69 的 RB_PRESSURE_NONE/MOD/HIGH/CRIT */
const PRESSURE_TEXT: Record<number, string> = {
  0: '无压力（NONE）',
  1: '温和（MOD）',
  2: '高压（HIGH）',
  3: '临界（CRIT）',
};

/* ============================ KPI 数据背板 ============================ */

export function KpiTile({
  label,
  value,
  unit,
  hint,
}: {
  label: string;
  value: ReactNode;
  unit: string;
  hint: string;
}) {
  return (
    <div data-testid="kpi-tile" className="rbc-tier-3 flex flex-col gap-0.5 px-3 py-2.5">
      <span className="text-[11px]" style={{ color: 'var(--rbc-text-secondary)' }}>
        {label}
      </span>
      <span className="font-mono text-xl leading-tight" style={{ color: 'var(--rbc-text-primary)' }}>
        {value}
        {unit && (
          <span className="ml-1 text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
            {unit}
          </span>
        )}
      </span>
      <span className="text-[11px] leading-snug" style={{ color: 'var(--rbc-text-tertiary)' }}>
        {hint}
      </span>
    </div>
  );
}

/** 带弹簧补间的 MB 读数：数值每 1s 刷新，硬跳会被误读成"数据抖了一下" */
export function AnimatedMB({ bytes }: { bytes: number }) {
  return <AnimatedValue value={bytes / MB} format={(n) => n.toFixed(1)} />;
}

/* ============================ L1 预算水位 ============================ */

export function BudgetGauge({ stats }: { stats: RbStats }) {
  const budgetMB = stats.EffectiveCacheMB;
  const usedMB = stats.CurBytes / MB;
  const pct = budgetMB > 0 ? Math.min(100, (usedMB / budgetMB) * 100) : null;
  const pressure = stats.PressureLevel === undefined
    ? '未提供'
    : PRESSURE_TEXT[stats.PressureLevel] ?? `未知档位 ${stats.PressureLevel}`;

  if (pct === null) {
    return (
      <div className="rbc-tier-3 px-3 py-3">
        <div className="text-sm" style={{ color: 'var(--rbc-warning-fg)' }}>
          生效上限为 0 MB
        </div>
        <p className="mt-1 text-xs leading-relaxed" style={{ color: 'var(--rbc-text-secondary)' }}>
          自动内存预算尚未算出（DynamicLimitMB=0）或配置值为 0。此时不画水位条：
          分母为 0 的进度条会显示成「0% 满」或「100% 满」两个互相矛盾的假象。
          到「设置 · 内存预算」确认 AutoMemory / CacheSizeMB。
        </p>
      </div>
    );
  }

  return (
    <>
      <div className="rbc-tier-3 px-3 py-3">
        <div className="flex items-baseline justify-between gap-2">
          <span className="font-mono text-lg" style={{ color: 'var(--rbc-text-primary)' }}>
            {usedMB.toFixed(1)} <span className="text-xs">MB</span>
          </span>
          <span className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
            占上限 {pct.toFixed(1)}%（上限 {budgetMB} MB）
          </span>
        </div>
        <div
          role="progressbar"
          aria-label="L1 缓存占用率"
          aria-valuemin={0}
          aria-valuemax={100}
          aria-valuenow={Math.round(pct)}
          className="mt-2 h-2 overflow-hidden rounded-full"
          style={{ background: 'var(--rbc-track-bg)' }}
        >
          <div
            className="h-2 rounded-full"
            style={{
              width: `${pct}%`,
              background: 'var(--rbc-chart-1)',
              transition: 'width var(--rbc-dur-320) ease',
            }}
          />
        </div>
      </div>

      <dl className="grid grid-cols-2 gap-2 text-xs sm:grid-cols-3">
        <Fact label="生效上限" value={`${budgetMB} MB`} />
        <Fact label="动态预算" value={stats.DynamicLimitMB === undefined ? '未提供' : `${stats.DynamicLimitMB} MB`} />
        {/* AvailablePhysMB 只在驱动侧 RbMemAvailableMB() 成功时非 0；
            0 是"未采样"，不是"没有可用内存"，不能显示成 0 MB。 */}
        <Fact
          label="可用物理内存"
          value={stats.AvailablePhysMB > 0 ? `${stats.AvailablePhysMB} MB` : '未采样'}
        />
        <Fact label="压力档位" value={pressure} />
        <Fact label="空闲回收" value={`${(stats.IdleReclaimBytes / MB).toFixed(1)} MB`} />
        <Fact label="净容量" value={`${stats.ChunkCount.toLocaleString('zh-CN')} 块`} />
      </dl>
    </>
  );
}

export function Fact({ label, value }: { label: string; value: string }) {
  return (
    <div>
      <dt className="text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
        {label}
      </dt>
      <dd className="font-mono" style={{ color: 'var(--rbc-text-secondary)' }}>
        {value}
      </dd>
    </div>
  );
}

/* ============================ 延迟分位表 ============================ */

export function LatencyTable({ stats }: { stats: RbStats }) {
  const rows = [
    {
      label: '命中读',
      ewma: stats.CacheReadLatencyUs,
      p50: stats.CacheReadLatP50Us,
      p95: stats.CacheReadLatP95Us,
      p99: stats.CacheReadLatP99Us,
      color: 'var(--rbc-chart-1)',
    },
    {
      label: '下盘读',
      ewma: stats.DiskReadLatencyUs,
      p50: stats.DiskReadLatP50Us,
      p95: stats.DiskReadLatP95Us,
      p99: stats.DiskReadLatP99Us,
      color: 'var(--rbc-chart-2)',
    },
  ] as const;

  const anySample = rows.some((r) => r.ewma > 0 || r.p50 > 0);

  return (
    <div className="rbc-tier-3 px-3 py-3">
      <div className="grid grid-cols-5 gap-2 text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
        <span />
        <span>EWMA</span>
        <span>P50</span>
        <span>P95</span>
        <span>P99</span>
      </div>
      {rows.map((r) => (
        <div
          key={r.label}
          className="mt-1.5 grid grid-cols-5 items-center gap-2 text-xs"
          style={{ borderTop: '1px solid var(--rbc-border)', paddingTop: 6 }}
        >
          <span className="flex items-center gap-1.5" style={{ color: 'var(--rbc-text-secondary)' }}>
            <i aria-hidden style={{ width: 8, height: 8, borderRadius: 2, background: r.color }} />
            {r.label}
          </span>
          <span className="font-mono" style={{ color: 'var(--rbc-text-primary)' }}>
            {r.ewma > 0 ? r.ewma.toLocaleString('zh-CN') : '—'}
          </span>
          <span className="font-mono" style={{ color: 'var(--rbc-text-secondary)' }}>
            {r.p50 > 0 ? r.p50.toLocaleString('zh-CN') : '—'}
          </span>
          <span className="font-mono" style={{ color: 'var(--rbc-text-secondary)' }}>
            {r.p95 > 0 ? r.p95.toLocaleString('zh-CN') : '—'}
          </span>
          <span className="font-mono" style={{ color: 'var(--rbc-text-secondary)' }}>
            {r.p99 > 0 ? r.p99.toLocaleString('zh-CN') : '—'}
          </span>
        </div>
      ))}
      <p className="mt-2 text-[11px] leading-relaxed" style={{ color: 'var(--rbc-text-tertiary)' }}>
        {anySample
          ? '分位来自驱动 log2 直方图（rbctl.c:RbLatPercentile），返回值是 2 的幂次下界；每 64 笔读抽样 1 笔，累计不复位。'
          : '尚无样本：每 64 笔读抽样 1 笔，多读写一些即出数。0 表示未采样，不画 0µs 假读数。'}
      </p>
    </div>
  );
}

/* ============================ 环境摘要 ============================ */

export function EnvSummary({ v }: { v: RbVersion | undefined }) {
  if (!v) {
    return (
      <p className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
        版本通道尚未返回（GET_VERSION 30s 轮询）。连接离线时这一格会一直为空，属正常。
      </p>
    );
  }
  const ver = `v${v.Major}.${v.Minor}.${v.Build}`;
  const test = v.TestSigned === 1;
  const signer = v.Signer.trim();
  /* [契约 B-6 / rbctl.c:756-758] 只有「TestSigned==0 且 Signer 非空」才能认正式签名。
   * 旧实现只要 TestSigned!==1 就写「正式签名」，而零缓冲回包会同时给出
   * TestSigned=0 + Signer='' —— 那是未知，不是正式签名。 */
  const signText = test ? '测试签名' : signer ? '正式签名' : '签名者未提供（未知）';

  return (
    <div className="flex flex-col gap-2">
      <dl className="grid grid-cols-2 gap-2 text-xs md:grid-cols-3">
        <Fact label="驱动版本" value={ver} />
        <Fact label="协议版本" value={`v${v.ProtocolVersion}`} />
        <Fact label="驱动名" value={v.Name || '（未提供）'} />
        <Fact label="签名态" value={signText} />
        <Fact label="签名者" value={signer || '（未提供）'} />
        {/* DriverFlags 在 rbctl.c:RbMsgGetVersion 里被 RtlZeroMemory 清零后**从未写入**，
            所以它恒为 0。这里显示原值并明确写「未填充」，避免被当成 Features\Flags。 */}
        <Fact label="DriverFlags" value={`${v.DriverFlags}（驱动未填充）`} />
      </dl>

      <div className="grid grid-cols-1 gap-2 text-[11px] md:grid-cols-3">
        <Unavailable
          label="部署序号 DeploySeq / DeployAck"
          why="需要注册表 Parameters 部署通道；桥接当前未暴露该路由"
        />
        <Unavailable
          label="上一轮关机落盘态"
          why="需要 RB2_IOCTL_SHUTDOWN_DIAG（0x906）；桥接未暴露"
        />
        <Unavailable label="驱动映像哈希 / 体积" why="需要读取驱动文件元信息；桥接未暴露" />
      </div>
      <p className="text-[11px] leading-relaxed" style={{ color: 'var(--rbc-text-tertiary)' }}>
        这三项不是「加载失败」，是本控制台目前**没有数据通道**：驱动侧有对应结构
        （SHUTDIAG / 注册表 DeploySeq），但 bridge 只转发了 RB_MSG 与 rbfeatctl
        已封装的命令。留空比填一个猜出来的值更安全 —— 猜错会让下一个人按错的契约写解析。
      </p>
    </div>
  );
}

export function Unavailable({ label, why }: { label: string; why: string }) {
  return (
    <div className="rbc-tier-3 px-2.5 py-2">
      <div style={{ color: 'var(--rbc-text-secondary)' }}>{label}</div>
      <div className="mt-0.5" style={{ color: 'var(--rbc-text-tertiary)' }}>
        未提供 · {why}
      </div>
    </div>
  );
}

import { useState, type ReactNode } from 'react';
export { default as Chart } from './BenefitChart';
import './benefit-chart.css';

export function ReadHeatmap({ rates, time }: { rates: number[]; time: string }) {
  const [selected, setSelected] = useState<number | null>(null);
  const peak = Math.max(...rates);
  const index = selected ?? rates.indexOf(peak);
  return (
    <div className="rbc-read-heat">
      <div className="rbc-heat-grid" role="img" aria-label="64 分片读速率热力图，8×8 网格"
        onPointerLeave={() => setSelected(null)}>
        {rates.map((v, i) => {
          const ratio = peak > 0 ? v / peak : 0;
          const color = ratio < .5
            ? `color-mix(in srgb, var(--rbc-chart-heat-2) ${ratio * 200}%, var(--rbc-chart-heat-1))`
            : `color-mix(in srgb, var(--rbc-chart-heat-3) ${ratio * 200 - 100}%, var(--rbc-chart-heat-2))`;
          return <span key={i} aria-hidden="true" data-selected={index === i}
            onPointerEnter={() => setSelected(i)}
            title={`分片 ${i} · ${v.toFixed(2)} MB/s`}
            style={{ background: color, gridColumn: Math.floor(i / 8) + 1, gridRow: 8 - i % 8 }}>
            <i style={{ width: ratio * 100 + '%' }} />
          </span>;
        })}
      </div>
      <div className="rbc-heat-scale"><span>0</span><i /><span>{peak.toFixed(2)} MB/s</span></div>
      <label>{time} · 分片 {index} · {rates[index]?.toFixed(2)} MB/s
        <input type="range" min={0} max={rates.length - 1} value={index} aria-label="查看分片读速率"
          aria-valuetext={`分片 ${index} · ${rates[index]?.toFixed(2)} MB/s`}
          onChange={e => setSelected(e.target.valueAsNumber)} />
      </label>
    </div>
  );
}

/** 图内空态：说明"为什么这里是空的 + 怎么让它有数据"，不画 0 曲线冒充收益 */
export function ChartEmpty({ children }: { children: ReactNode }) {
  return (
    <p className="py-6 text-center text-xs" style={{ color: 'var(--rbc-text-tertiary)', lineHeight: 1.7 }}>
      {children}
    </p>
  );
}

/** 双条对比：最新采样 命中/下盘/总写 三条水平条（WPF DualBarCompare 语义） */
export function DualBarCompare({
  hitMBps,
  diskMBps,
  writeMBps,
}: {
  hitMBps: number;
  diskMBps: number;
  writeMBps: number;
}) {
  const rows: Array<{ label: string; v: number; color: string }> = [
    { label: '命中读', v: hitMBps, color: 'var(--rbc-chart-1)' },
    { label: '下盘读', v: diskMBps, color: 'var(--rbc-chart-2)' },
    { label: '总写', v: writeMBps, color: 'var(--rbc-chart-heat-3)' },
  ];
  const max = Math.max(...rows.map((r) => r.v), 1);
  return (
    <div className="flex flex-col gap-3">
      {rows.map((r) => (
        <div key={r.label}>
          <div className="mb-1 flex justify-between text-xs">
            <span style={{ color: 'var(--rbc-text-secondary)' }}>{r.label}</span>
            <span className="font-mono text-xs" style={{ color: 'var(--rbc-text-primary)' }}>
              {r.v.toFixed(2)} MB/s
            </span>
          </div>
          <div style={{ height: 8, background: 'var(--rbc-chart-track)', borderRadius: 4 }}>
            <div
              style={{
                height: 8,
                width: `${(r.v / max) * 100}%`,
                background: r.color,
                borderRadius: 4,
                transition: 'width var(--rbc-dur-320) ease',
              }}
            />
          </div>
        </div>
      ))}
      {hitMBps === 0 && diskMBps === 0 && writeMBps === 0 && (
        <p className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
          本次采样期间没有 I/O。
        </p>
      )}
    </div>
  );
}

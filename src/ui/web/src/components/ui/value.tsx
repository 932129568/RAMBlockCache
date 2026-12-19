import { useId } from 'react';
import type { ReactNode } from 'react';
import { useAnimatedNumber } from '@lib/motion';

export function AnimatedValue({
  value,
  format = (n) => n.toLocaleString('zh-CN'),
  className,
}: {
  value: number;
  format?: (n: number) => string;
  className?: string | undefined;
}) {
  const text = format(useAnimatedNumber(value));
  return <span className={className}>{text}</span>;
}

/* ============================ Metric ============================ */

export function Metric({
  label,
  value,
  hint,
  tone,
}: {
  label: string;
  value: ReactNode;
  hint?: string | undefined;
  tone?: 'ok' | 'warn' | 'danger' | undefined;
}) {
  const toneColor =
    tone === 'ok'
      ? 'var(--rbc-success-fg)'
      : tone === 'warn'
        ? 'var(--rbc-warning-fg)'
        : tone === 'danger'
          ? 'var(--rbc-danger-fg)'
          : 'var(--rbc-text-primary)';
  return (
    <div className="rbc-card !rounded-[var(--rbc-radius-md)] !p-3">
      <div className="text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
        {label}
      </div>
      <div
        className={`mt-1 font-mono text-xl leading-tight ${tone ? '' : 'rbc-value-glow'}`}
        style={tone ? { color: toneColor } : undefined}
      >
        {value}
      </div>
      {hint && (
        <div className="mt-0.5 text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
          {hint}
        </div>
      )}
    </div>
  );
}

/* ============================ Donut（百分比环）============================ */

export function Donut({
  percent,
  size = 150,
  stroke = 12,
  label,
  sub,
}: {
  percent: number | null;
  size?: number | undefined;
  stroke?: number | undefined;
  label: string;
  sub?: string | undefined;
}) {
  const R = (size - stroke) / 2;
  const C = 2 * Math.PI * R;
  const shown = percent === null ? null : Math.max(0, Math.min(100, percent));
  const live = useAnimatedNumber(shown ?? 0);
  const gradientId = useId();

  return (
    <svg width={size} height={size} role="img" aria-label={`${label} ${shown === null ? '无数据' : `${shown.toFixed(1)}%`}`}>
      <defs>
        <linearGradient id={gradientId} x1="0" y1="0" x2="1" y2="1">
          <stop offset="0" stopColor="var(--rbc-accent-hover)" />
          <stop offset="1" stopColor="var(--rbc-accent-active)" />
        </linearGradient>
      </defs>
      <circle cx={size / 2} cy={size / 2} r={R} fill="none" stroke="var(--rbc-track-bg)" strokeWidth={stroke} />
      {shown !== null && shown > 0 && (
        <circle
          cx={size / 2}
          cy={size / 2}
          r={R}
          fill="none"
          stroke={`url(#${gradientId})`}
          strokeWidth={stroke}
          strokeLinecap="round"
          strokeDasharray={`${(live / 100) * C} ${C}`}
          transform={`rotate(-90 ${size / 2} ${size / 2})`}
        />
      )}
      <text
        x={size / 2}
        y={size / 2 - 2}
        textAnchor="middle"
        fontSize={size / 5.2}
        fontWeight={600}
        fontFamily="var(--rbc-font-mono)"
        fill="var(--rbc-text-primary)"
      >
        {shown === null ? '—' : `${live.toFixed(1)}%`}
      </text>
      <text x={size / 2} y={size / 2 + 18} textAnchor="middle" fontSize={11} fill="var(--rbc-text-tertiary)">
        {label}
      </text>
      {sub && (
        <text x={size / 2} y={size / 2 + 34} textAnchor="middle" fontSize={10} fill="var(--rbc-text-tertiary)">
          {sub}
        </text>
      )}
    </svg>
  );
}

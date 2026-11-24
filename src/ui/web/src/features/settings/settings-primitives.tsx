/**
 * 设置页的表单原语（从 966 行的 SettingsPage.tsx 拆出，2026-11-21）。
 *
 * 这些组件只负责"一行标签 + 一个控件"的排版与可访问性，不持有任何状态：
 *   - Row：右对齐开关/自定义控件
 *   - Num / Select：原生 input/select，**必须把 name 透传下去** ——
 *     SettingsPage.contract.test.tsx 靠 `[name=...]` 判定字段绑定是否还在，
 *     这是拆分时唯一 tsc 看不见的错误（字段丢了 register 只会表现为"点了没反应"）。
 *   - SectionCard：分组卡骨架，带固定 id 供左侧锚点目录跳转。
 *
 * 视觉层级：分组卡是 Tier 2 叙事容器；卡内的输入控件是 Tier 3 的形态
 * （.rbc-input 自带不透明背板），不再叠 backdrop-filter。
 */

import type { ReactNode } from 'react';
import { Hint } from '@components/ui';

export function SectionCard({
  id,
  index,
  kicker,
  note,
  children,
}: {
  id: string;
  index: number;
  kicker: string;
  note?: string;
  children: ReactNode;
}) {
  return (
    <section
      id={id}
      data-testid="settings-section"
      className="rbc-tier-2 rbc-fade-up flex flex-col gap-3 p-4"
      style={{ scrollMarginTop: 12 }}
      aria-labelledby={`${id}-title`}
    >
      <div className="flex items-baseline gap-2 border-b pb-2" style={{ borderColor: 'var(--rbc-border)' }}>
        <span
          className="font-mono text-[11px]"
          style={{ color: 'var(--rbc-accent)' }}
          aria-hidden
        >
          {String(index).padStart(2, '0')}
        </span>
        <h2 id={`${id}-title`} className="text-sm font-medium" style={{ color: 'var(--rbc-text-primary)' }}>
          {kicker}
        </h2>
        {note && (
          <span className="ml-auto text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
            {note}
          </span>
        )}
      </div>
      <div className="flex flex-col gap-2.5">{children}</div>
    </section>
  );
}

export function Row({ label, hint, children }: { label: string; hint?: string; children: ReactNode }) {
  return (
    <div className="flex items-center justify-between gap-3 text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
      <span>{hint ? <Hint text={hint}>{label}</Hint> : label}</span>
      {children}
    </div>
  );
}

export function Num({
  label,
  hint,
  min,
  max,
  ...rest
}: {
  label: string;
  hint?: string;
  min?: number | string;
  max?: number | string;
} & React.InputHTMLAttributes<HTMLInputElement>) {
  return (
    <label className="flex items-center justify-between gap-3 text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
      <span>{hint ? <Hint text={hint}>{label}</Hint> : label}</span>
      <input type="number" min={min} max={max} className="rbc-input" style={{ width: 120 }} {...rest} />
    </label>
  );
}

export function Select({
  label,
  hint,
  options,
  ...rest
}: {
  label: string;
  hint?: string;
  options: Array<{ value: number; text: string }>;
} & React.SelectHTMLAttributes<HTMLSelectElement>) {
  return (
    <label className="flex items-center justify-between gap-3 text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
      <span>{hint ? <Hint text={hint}>{label}</Hint> : label}</span>
      <select className="rbc-input" style={{ width: 180 }} {...rest}>
        {options.map((o) => (
          <option key={o.value} value={o.value}>
            {o.text}
          </option>
        ))}
      </select>
    </label>
  );
}

export function ReadOnly({
  label,
  value,
  hint,
  wrap,
}: {
  label: string;
  value: string | number;
  hint?: string;
  /** 长值（如 VolumeFilter 的 JSON）允许折行，否则会顶出卡片 */
  wrap?: boolean;
}) {
  return (
    <div className="flex items-baseline justify-between gap-3 text-xs">
      <span style={{ flex: '0 0 auto', color: 'var(--rbc-text-secondary)' }}>
        {hint ? <Hint text={hint}>{label}</Hint> : label}
      </span>
      <span
        className="font-mono"
        style={{
          color: 'var(--rbc-text-tertiary)',
          textAlign: 'right',
          ...(wrap ? { wordBreak: 'break-all', flex: '1 1 auto' } : {}),
        }}
      >
        {value}
      </span>
    </div>
  );
}

/** 折叠块：高阶参数的渐进披露容器（默认收起，summary 写清"展开会看到什么"） */
export function Advanced({
  title,
  impact,
  children,
}: {
  title: string;
  impact: string;
  children: ReactNode;
}) {
  return (
    <details className="rbc-tier-3 px-3 py-2.5">
      <summary className="cursor-pointer select-none text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
        {title}
        <span className="ml-2" style={{ color: 'var(--rbc-text-tertiary)' }}>
          · {impact}
        </span>
      </summary>
      <div className="mt-3 flex flex-col gap-2.5">{children}</div>
    </details>
  );
}

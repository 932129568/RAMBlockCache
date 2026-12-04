/**
 * 收益页的图表壳与图位空态（2026-11-21 从 BenefitPage.tsx 原样搬出）。
 *
 * 只搬不改：echarts 组件注册清单、首次/更新动效策略、axis 取色方式、
 * `connectNulls: false` 的断线语义全部保持原样 —— 这些是**数据表达**的一部分，
 * 重构布局不应该顺手动它们。
 */

import { useEffect, useRef, type ReactNode } from 'react';
import * as echarts from 'echarts/core';
import { LineChart, HeatmapChart } from 'echarts/charts';
import {
  DataZoomComponent,
  GridComponent,
  LegendComponent,
  TooltipComponent,
  VisualMapComponent,
} from 'echarts/components';
import { CanvasRenderer } from 'echarts/renderers';
import type { EChartsCoreOption } from 'echarts/core';
import { ensureRbcTheme } from '@lib/echarts-theme';
import { useMotion } from '@lib/motion';

/* [UI-2026-11-12 真缺陷] echarts 6 的 core 是**按需注册**：没 use() 的组件不会报错，
 * 直接静默不渲染。此前这里只注册了 Line/Heatmap/Grid/Tooltip/VisualMap，
 * 于是：
 *   - `legend` 两系列图（读吞吐对比 / 写吞吐）的图例**从来没出现过**——
 *     读者无法分辨哪条线是"命中读"、哪条是"下盘读"，多系列图退化成两根无标注曲线；
 *   - `dataZoom` 的 slider 也不渲染，grid.bottom 预留的 52px 成了空白。
 * 二者都不影响 tsc / vite build / 运行时无异常，只有肉眼看截图才发现。
 * 教训：tree-shaking 版 echarts 的 option 字段缺失是"静默失败"，必须按图表
 * 实际用到的组件清单逐项核对。 */
echarts.use([
  LineChart,
  HeatmapChart,
  DataZoomComponent,
  GridComponent,
  LegendComponent,
  TooltipComponent,
  VisualMapComponent,
  CanvasRenderer,
]);

/**
 * 图表取色 —— 只从 tokens.css 的令牌读，**不写死任何颜色字面量**。
 *
 * canvas 拿不到 CSS 变量，只能在运行期 `getComputedStyle` 读一次；读不到时
 * 返回 `undefined`，交给 echarts 自己的默认调色板，而不是塞一个可能与令牌
 * 不同步的十六进制兜底值（那种兜底一旦生效就是"图表颜色和主题不一致"，
 * 比缺色更难排查）。真实运行时令牌一定存在，这条路径只在无样式的测试环境生效。
 */
export function tok(name: string): string | undefined {
  if (typeof document === 'undefined') return undefined;
  const v = getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  return v || undefined;
}

export function axisOf(): { axisLine: object; axisLabel: object; splitLine: object } {
  const grid = tok('--rbc-chart-grid');
  const label = tok('--rbc-chart-axis-text');
  return {
    axisLine: { lineStyle: { color: grid } },
    axisLabel: { color: label },
    splitLine: { lineStyle: { color: grid } },
  };
}

/** 热力色阶：三项全部取到才交给 visualMap，缺项就整体不指定（走 echarts 默认） */
export function heatRange(): string[] | undefined {
  const colors = ['--rbc-chart-heat-1', '--rbc-chart-heat-2', '--rbc-chart-heat-3'].map(tok);
  const ok = colors.filter((c): c is string => !!c);
  return ok.length === 3 ? ok : undefined;
}

/** echarts 挂载/随 option 更新/随容器缩放的通用壳 */
export function Chart({
  option,
  height,
  label,
}: {
  option: EChartsCoreOption;
  height: number;
  label: string;
}) {
  const ref = useRef<HTMLDivElement>(null);
  const chartRef = useRef<ReturnType<typeof echarts.init> | null>(null);
  /* [A8 2026-11-11] 入场动效只在**首帧**播放一次。
   *
   * 原实现全部 4 张图都写死 `animation: false`——原因大概率是担心
   * 每秒采样刷新时动画反复重播导致抖动。但代价是"图表直接跳出来"，
   * 数据从 0 到满屏没有任何叙事。
   *
   * 正确解法是区分**首次绘制**与**增量更新**：
   *   - 首次：animationDuration 420ms，线条从左向右生长（echarts 原生
   *     的 clip 动画），让"这里有一条趋势"这件事本身被看见；
   *   - 更新：animationDurationUpdate 0 —— 数据每秒变一次，任何补间都会
   *     变成永久抖动的噪声。用户要看的是**当前值**，不是动画。
   * 减弱动效时两者都置 0（首帧也直接到位）。 */
  const firstRef = useRef(true);
  const { reduce } = useMotion();

  useEffect(() => {
    if (!ref.current) return;
    ensureRbcTheme();
    const chart = echarts.init(ref.current, 'rbc');
    chartRef.current = chart;
    const ro = new ResizeObserver(() => chart.resize());
    ro.observe(ref.current);
    const mo = new MutationObserver(() => {
      ensureRbcTheme();
      const fg = getComputedStyle(document.documentElement).getPropertyValue('--rbc-text-secondary').trim();
      if (fg) chart.setOption({ textStyle: { color: fg } }, { lazyUpdate: true });
    });
    mo.observe(document.documentElement, { attributes: true, attributeFilter: ['data-rbc-polarity'] });
    return () => {
      mo.disconnect();
      ro.disconnect();
      chart.dispose();
      chartRef.current = null;
      firstRef.current = true;
    };
  }, []);

  useEffect(() => {
    const chart = chartRef.current;
    if (!chart) return;
    const first = firstRef.current;
    firstRef.current = false;
    chart.setOption(
      {
        ...option,
        animation: first && !reduce,
        animationDuration: first && !reduce ? 420 : 0,
        animationDurationUpdate: 0,
        animationEasing: 'cubicOut',
      },
      { notMerge: false, lazyUpdate: true },
    );
  }, [option, reduce]);

  return <div ref={ref} role="img" aria-label={label} style={{ height }} />;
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
          尚无 I/O 采样（最近 1s）。
        </p>
      )}
    </div>
  );
}

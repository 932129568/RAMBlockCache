/**
 * 诊断页的判定与文案表 —— 纯函数 + 常量，从 DiagnosticsPage.tsx 取出。
 *
 * 取出的动机：这些是**口径**（通道四态、日志级别、结论优先级），不是版式。
 * 版式可以反复调，口径不该跟着页面文件一起漂。
 *
 * 结论优先级沿用原实现，一字未改：失败 > 超 SLO > 单次偏慢 > 正常未调用。
 * "未调用"必须显式说出来 —— 页面刚打开时格子全是灰的，不说清楚会被读成
 * "通道全坏了"。
 */

import { RB_LOG_LEVEL, RB_OP, RB_PHASE } from '@protocol/constants';
import type { ChannelView } from '@state/trace-store';

export const OP_TEXT: Record<number, string> = {
  [RB_OP.BENCHMARK]: '基准测试',
  [RB_OP.PRESET_APPLY]: '预设应用',
  [RB_OP.UNMOUNT]: '卸载回写',
  [RB_OP.L2_REBUILD]: 'L2 重建',
};

export const PHASE_TEXT: Record<number, string> = {
  [RB_PHASE.START]: '开始',
  [RB_PHASE.PROGRESS]: '进行中',
  [RB_PHASE.DONE]: '完成',
};

export const LEVEL_TEXT: Record<number, string> = {
  [RB_LOG_LEVEL.INFO]: '信息',
  [RB_LOG_LEVEL.WARN]: '警告',
  [RB_LOG_LEVEL.ERROR]: '错误',
};

export const LEVEL_COLOR: Record<number, string> = {
  [RB_LOG_LEVEL.INFO]: 'var(--rbc-text-secondary)',
  [RB_LOG_LEVEL.WARN]: 'var(--rbc-warning-fg)',
  [RB_LOG_LEVEL.ERROR]: 'var(--rbc-danger-fg)',
};

/** formatRbLogStatus 的 tone 对应的语义色令牌（用于日志状态徽标）。 */
export const STATUS_TONE_COLOR: Record<'emerald' | 'cyan' | 'amber' | 'rose', string> = {
  emerald: 'var(--rbc-success-fg)',
  cyan: 'var(--rbc-accent)',
  amber: 'var(--rbc-warning-fg)',
  rose: 'var(--rbc-danger-fg)',
};

/**
 * [UI-2026-11-12 真缺陷] `Status` 字段**不总是** NTSTATUS。
 *
 * 改前渲染规则是 `l.Status !== 0` → 一律当红色错误码打出来。实测日志列表里
 * 连续五行信息级日志（"system volume opt-in ON by user"）后面都挂着红色的
 * `0xFFFFFFFF`，看起来像五条故障——而它们全是正常的开关操作记录。
 *
 * 根因在驱动侧：`rbctl.c:269` 把 `SystemVolumeCached` 这个**布尔配置值**当成
 * `Status` 传给 `RbLog()`：
 *   `RbLog(0, __LINE__, (LONG)msg->Data.Config.SystemVolumeCached, ...)`
 * 配置为 TRUE 时该值是 `0xFFFFFFFF`。这不是错误码，是"本记录不携带状态"。
 *
 * 处置：驱动侧语义瑕疵留待下一轮驱动批次修（改 `.c` 会动 `.sys` 哈希，
 * 而当前源码树与已部署物本就分叉，不宜再叠加）。UI 侧先按 NTSTATUS 的**真实
 * 编码规则**判定，不再谎报红色：
 *   - `0` 与 `0xFFFFFFFF` → 不带状态，不显示；
 *   - 高两位为 `11`（≥0xC0000000）→ 真错误，红色；
 *   - 其余（如 0x80000000 段的 warning、或塞进来的小整数）→ 中性灰。
 *
 * [2026-11-21 补] 判红那一步原来是 `(u & 0xc0000000) === 0xc0000000`：
 * JS 的位运算结果**是有符号 32 位**，`0xC0000001 & 0xC0000000` 得 -1073741824，
 * 永远不等于字面量 3221225472 —— 也就是说真错误码从来没有被标红过，与注释
 * 不符。改为无符号比较 `u >= 0xc0000000`，这才是上面那三条规则的字面实现。
 */
export function statusOf(st: number): { text: string; error: boolean } | null {
  const u = st >>> 0;
  if (u === 0 || u === 0xffffffff) return null;
  return {
    text: `0x${u.toString(16).toUpperCase()}`,
    error: u >= 0xc0000000,
  };
}

export type DiagnosticTone = 'ok' | 'warn' | 'danger' | 'neutral';

export interface DiagnosticVerdict {
  tone: DiagnosticTone;
  badge: string;
  /** 一句话结论（含 ERROR 日志条数的追加句） */
  text: string;
  /** 供首屏计数块使用，避免页面再算一遍 */
  failed: number;
  breached: number;
  slow: number;
  called: number;
}

export function deriveDiagnosticVerdict(channels: ChannelView[], errLogs: number): DiagnosticVerdict {
  const called = channels.filter((c) => c.state !== 0);
  const failed = channels.filter((c) => c.state === 3);
  const slow = channels.filter((c) => c.state === 2);
  const breached = channels.filter((c) => c.sloBreached);

  const tone: DiagnosticTone =
    failed.length > 0
      ? 'danger'
      : breached.length > 0 || slow.length > 0
        ? 'warn'
        : called.length > 0
          ? 'ok'
          : 'neutral';

  let text: string;
  if (called.length === 0) {
    text =
      '通道还没产生调用样本——页面刚打开，或桥接不通。下面几段会是空的，那是「还没问到」，不是「问坏了」。';
  } else if (failed.length > 0) {
    text = `${failed.length} 个通道失败（${failed.map((c) => c.name).join('、')}），另有 ${breached.length} 个超 SLO。先看下面日志段的错误行。`;
  } else if (breached.length > 0) {
    text = `${called.length} 个通道已产生样本，其中 ${breached.length} 个 P95 超出 SLO（${breached.map((c) => c.name).join('、')}）——功能可用，但这条通道在变慢。`;
  } else if (slow.length > 0) {
    text = `${called.length} 个通道已产生样本，全部未超 SLO；其中 ${slow.length} 个单次时延 ≥50ms（${slow.map((c) => c.name).join('、')}）。`;
  } else {
    text = `${called.length} 个通道已产生样本，全部正常且未超 SLO。`;
  }
  if (errLogs > 0) text += ` 日志环里有 ${errLogs} 条 ERROR。`;

  const badge =
    tone === 'danger'
      ? `${failed.length} 通道失败`
      : tone === 'warn'
        ? `${breached.length || slow.length} 通道偏慢`
        : tone === 'ok'
          ? '通道正常'
          : '尚无样本';

  return { tone, badge, text, failed: failed.length, breached: breached.length, slow: slow.length, called: called.length };
}

/**
 * 诊断页的三块"可观测性面板"（2026-11-21 从 DiagnosticsPage.tsx 拆出）。
 *
 * 只搬不改渲染语义：虚拟滚动的行高/overscan、日志排序默认值（时间降序）、
 * 状态列的双轨解析（formatRbLogStatus / statusOf）全部保持原样。
 * 版式按视觉三层分级归位：这些面板是**精密数据区**，一律 Tier 3 背板，
 * 由页面套 `.rbc-tier-3`，本文件不自己开玻璃。
 */

import { useMemo, useRef, useState } from 'react';
import { useVirtualizer } from '@tanstack/react-virtual';
import { RB_LOG_LEVEL } from '@protocol/constants';
import type { RbEventRec, RbLogRec } from '@protocol/types';
import { Button, Icons } from '@components/ui';
import { filetimeToTime } from '@lib/time';
import {
  classifyL2Window,
  formatRbLogStatus,
  RB2F_L2,
  RB2F_WBCOAL,
  type L2TelemetrySample,
} from '../../utils/l2Diagnostics';
import { LEVEL_COLOR, LEVEL_TEXT, OP_TEXT, PHASE_TEXT, STATUS_TONE_COLOR, statusOf } from './diagnostics-facts';

/* ============================ ① 事件 ============================ */

export function EventPanel({
  events,
  driverOnline,
  isPending,
  isError,
  errorMessage,
}: {
  events: RbEventRec[];
  driverOnline: boolean;
  isPending: boolean;
  isError: boolean;
  errorMessage: string | null;
}) {
  if (!driverOnline) {
    return <p role="status">驱动连接就绪后读取事件环。</p>;
  }
  if (isPending) {
    return (
      <p className="text-sm" style={{ color: 'var(--rbc-text-secondary)' }}>
        正在读取事件环…
      </p>
    );
  }
  if (isError) {
    return (
      <p role="alert" className="text-sm" style={{ color: 'var(--rbc-danger-fg)' }}>
        事件读取失败：{errorMessage}
      </p>
    );
  }
  if (events.length === 0) {
    return (
      <p className="text-sm" style={{ color: 'var(--rbc-text-tertiary)' }}>
        暂无事件（卸载回写 / L2 重建等操作发生时在此滚动出现）
      </p>
    );
  }
  return (
    <ul className="max-h-72 overflow-y-auto font-mono text-xs" aria-label="操作进度事件列表">
      {events.map((e) => (
        <li
          key={e.Seq}
          className="flex items-baseline gap-3 border-b py-1"
          style={{ borderColor: 'var(--rbc-border)' }}
        >
          <span style={{ color: 'var(--rbc-text-tertiary)' }}>#{e.Seq}</span>
          <span style={{ color: 'var(--rbc-accent)' }}>{OP_TEXT[e.OpType] ?? `OpType ${e.OpType}`}</span>
          <span style={{ color: 'var(--rbc-text-secondary)' }}>
            {PHASE_TEXT[e.Phase] ?? (e.Phase === 0 ? '—' : `Phase ${e.Phase}`)}
          </span>
          {e.Percent > 0 && <span style={{ color: 'var(--rbc-text-secondary)' }}>{e.Percent}%</span>}
          <span className="flex-1 truncate" style={{ color: 'var(--rbc-text-primary)' }}>
            {e.StageText || '（无阶段文案）'}
          </span>
        </li>
      ))}
    </ul>
  );
}

/* ============================ ② 日志 ============================ */

export function LogPanel({
  logs,
  driverOnline,
  isPending,
  isError,
  errorMessage,
  onRefresh,
  onOpenDir,
}: {
  logs: RbLogRec[];
  driverOnline: boolean;
  isPending: boolean;
  isError: boolean;
  errorMessage: string | null;
  onRefresh: () => void;
  onOpenDir: () => void;
}) {
  const [levelFilter, setLevelFilter] = useState<number | 'all'>('all');
  const filtered = useMemo(
    () => (levelFilter === 'all' ? logs : logs.filter((l) => l.Level === levelFilter)),
    [logs, levelFilter],
  );

  // 排序：默认时间降序（最新在上）。注：@tanstack/react-table 已装 v9
  //（破坏性大版本，API 迁移待官方文档补齐后接入），此处先以手写排序交付同 UX。
  const [sort, setSort] = useState<{ key: keyof RbLogRec; desc: boolean }>({
    key: 'Ticks',
    desc: true,
  });
  const rows = useMemo(() => {
    const arr = [...filtered];
    arr.sort((a, b) => {
      const av = a[sort.key];
      const bv = b[sort.key];
      let c = 0;
      if (typeof av === 'string' && typeof bv === 'string') {
        c = av.localeCompare(bv);
      } else {
        const na = Number(av);
        const nb = Number(bv);
        c = (Number.isFinite(na) ? na : 0) - (Number.isFinite(nb) ? nb : 0);
      }
      return sort.desc ? -c : c;
    });
    return arr;
  }, [filtered, sort]);

  function toggleSort(key: keyof RbLogRec): void {
    setSort((s) => (s.key === key ? { key, desc: !s.desc } : { key, desc: true }));
  }

  const scrollRef = useRef<HTMLDivElement>(null);
  const virtualizer = useVirtualizer({
    count: rows.length,
    getScrollElement: () => scrollRef.current,
    estimateSize: () => 24,
    overscan: 8,
  });

  return (
    <>
      <div className="mb-3 flex flex-wrap items-center gap-2">
        <select
          aria-label="日志级别筛选"
          value={String(levelFilter)}
          onChange={(e) => {
            if (e.target.value === 'all') { setLevelFilter('all'); return; }
            const parsed = Number(e.target.value);
            if (Number.isFinite(parsed)) setLevelFilter(parsed);
          }}
          className="rbc-input text-xs"
        >
          <option value="all">全部级别</option>
          <option value={RB_LOG_LEVEL.INFO}>信息</option>
          <option value={RB_LOG_LEVEL.WARN}>警告</option>
          <option value={RB_LOG_LEVEL.ERROR}>错误</option>
        </select>
        <span className="flex-1" />
        <Button
          tone="ghost"
          icon={<Icons.refresh size={14} />}
          onClick={onRefresh}
          ariaLabel="刷新驱动日志"
          disabled={!driverOnline}
        >
          刷新
        </Button>
        <Button tone="ghost" onClick={onOpenDir} ariaLabel="在资源管理器中打开日志目录">
          打开日志目录
        </Button>
      </div>

      {!driverOnline ? (
        <p role="status">驱动连接就绪后读取环形日志。</p>
      ) : isPending ? (
        <p className="text-sm" style={{ color: 'var(--rbc-text-secondary)' }}>
          正在读取环形日志…
        </p>
      ) : isError ? (
        <p role="alert" className="text-sm" style={{ color: 'var(--rbc-danger-fg)' }}>
          日志读取失败：{errorMessage}
        </p>
      ) : rows.length === 0 ? (
        <p className="text-sm" style={{ color: 'var(--rbc-text-tertiary)' }}>
          {logs.length === 0 ? '日志环为空（驱动刚启动、无日志写入）' : '当前筛选下无日志'}
        </p>
      ) : (
        <>
          {/* 排序表头：点击切换升/降序（react-table v9 迁移前的手写排序） */}
          <div
            className="flex items-center gap-3 border-b pb-1 text-xs"
            style={{ borderColor: 'var(--rbc-border)', color: 'var(--rbc-text-tertiary)' }}
          >
            {(
              [
                ['Ticks', '时间', 90],
                ['Level', '级别', 60],
                ['Text', '内容', 0],
                ['Status', '状态', 90],
              ] as const
            ).map(([key, label, w]) => (
              <button
                key={key}
                type="button"
                onClick={() => toggleSort(key)}
                className="rbc-btn rbc-btn-ghost !px-1 !py-0"
                style={w === 0 ? { flex: '1' } : { width: w }}
              >
                {label}
                {sort.key === key ? (sort.desc ? ' ↓' : ' ↑') : ''}
              </button>
            ))}
          </div>
          <div
            ref={scrollRef}
            className="max-h-72 overflow-y-auto font-mono text-xs"
            aria-label="驱动日志列表"
          >
            <div style={{ height: virtualizer.getTotalSize(), position: 'relative' }}>
              {virtualizer.getVirtualItems().map((vi) => {
                const l = rows[vi.index];
                if (!l) return null;
                return (
                  <div
                    key={l.Ticks + '-' + vi.index}
                    className="absolute left-0 w-full"
                    style={{
                      height: 24,
                      transform: `translateY(${vi.start}px)`,
                      display: 'flex',
                      alignItems: 'center',
                      gap: 12,
                      borderBottom: '1px solid var(--rbc-border)',
                    }}
                  >
                    <span style={{ color: 'var(--rbc-text-tertiary)', width: 90 }}>
                      {filetimeToTime(l.Ticks)}
                    </span>
                    <span
                      style={{
                        color: LEVEL_COLOR[l.Level] ?? 'var(--rbc-text-secondary)',
                        width: 60,
                      }}
                    >
                      {LEVEL_TEXT[l.Level] ?? `L${l.Level}`}
                    </span>
                    <span className="flex-1 truncate" style={{ color: 'var(--rbc-text-primary)' }} title={l.Text}>
                      {l.Text || '（空）'}
                    </span>
                    {(() => {
                      /* [235 Phase 2 / BUG-NEW-04] SystemVolumeCached 的 opt-in
                       * 日志把布尔值塞在 Status 里；用 formatRbLogStatus 双轨
                       * 解析成明确的 ON/OFF 徽标，避免被误读成 NTSTATUS 故障码。
                       * 其余日志沿用原 statusOf() 的十六进制渲染，行为不变。 */
                      const fmt = formatRbLogStatus({
                        level: l.Level,
                        srcLine: l.Src,
                        status: l.Status,
                        text: l.Text,
                      });
                      if (/system volume opt-in/i.test(l.Text)) {
                        return (
                          <span
                            style={{
                              width: 90,
                              textAlign: 'right',
                              color: STATUS_TONE_COLOR[fmt.tone],
                            }}
                            title="SystemVolumeCached opt-in 状态（双轨兼容解析）"
                          >
                            {fmt.label}
                          </span>
                        );
                      }
                      const s = statusOf(l.Status);
                      if (!s) return null;
                      return (
                        <span
                          style={{
                            width: 90,
                            textAlign: 'right',
                            color: s.error ? 'var(--rbc-danger-fg)' : 'var(--rbc-text-tertiary)',
                          }}
                          title={s.error ? 'NTSTATUS 错误码' : '非错误码（记录附带的状态值）'}
                        >
                          {s.text}
                        </span>
                      );
                    })()}
                  </div>
                );
              })}
            </div>
          </div>
        </>
      )}
    </>
  );
}

/* ============================ ③ 落盘历史 ============================ */

export interface LogFileEntry {
  name: string;
  size: number;
  mtime: number;
}

export interface LogFileBody {
  name: string;
  size: number;
  truncated: boolean;
  text: string;
}

export function ArchivePanel({
  files,
  filesPending,
  filesError,
  onRetry,
  fileOpen,
  filePending,
  fileError,
  fileBody,
  onToggle,
}: {
  files: LogFileEntry[] | undefined;
  filesPending: boolean;
  filesError: string | null;
  onRetry: () => void;
  fileOpen: string | null;
  filePending: boolean;
  fileError: string | null;
  fileBody: LogFileBody | undefined;
  onToggle: (name: string) => void;
}) {
  return (
    <>
      {filesError && (
        <div role="alert" className="mb-2 text-xs" style={{ color: 'var(--rbc-danger-fg)' }}>
          读取日志列表失败（{filesError}）{files?.length ? '。下方保留上次的列表。' : ''}
          <button type="button" className="ml-2 underline" onClick={onRetry}>重试</button>
        </div>
      )}
      {filesPending ? (
        <p className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
          正在读取…
        </p>
      ) : filesError && !files?.length ? null : (files?.length ?? 0) === 0 ? (
        <p className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
          暂无落盘日志文件。
        </p>
      ) : (
        <ul className="mb-3 flex flex-wrap gap-2" aria-label="落盘日志文件列表">
          {(files ?? []).map((f) => (
            <li key={f.name}>
              <button
                type="button"
                onClick={() => onToggle(f.name)}
                className="rbc-input text-xs"
                aria-pressed={fileOpen === f.name}
                style={
                  fileOpen === f.name
                    ? { borderColor: 'var(--rbc-accent)', color: 'var(--rbc-accent)' }
                    : undefined
                }
              >
                {f.name}
                <span style={{ color: 'var(--rbc-text-tertiary)', marginLeft: 6 }}>
                  {(f.size / 1024).toFixed(0)} KB
                </span>
              </button>
            </li>
          ))}
        </ul>
      )}
      {fileOpen && filePending && (
        <p className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
          正在读取 {fileOpen}…
        </p>
      )}
      {fileOpen && fileError && (
        <p role="alert" className="text-xs" style={{ color: 'var(--rbc-danger-fg)' }}>
          读取失败：{fileError}
        </p>
      )}
      {fileOpen && fileBody && (
        <>
          {fileBody.truncated && (
            <p className="mb-1 text-xs" style={{ color: 'var(--rbc-warning-fg)' }}>
              文件较大（{(fileBody.size / 1024).toFixed(0)} KiB），仅显示末尾最多 64 KiB。
            </p>
          )}
          <pre
            className="max-h-64 overflow-auto rounded p-2 font-mono text-xs"
            style={{
              /* [F-UI1 2026-11-11] --rbc-surface-2 从未定义 → 裸 var() 整条失效，
                 日志块底色实为透明（与页面底色重合，层次丢失）。改用输入层底色。 */
              background: 'var(--rbc-bg-input)',
              color: 'var(--rbc-text-secondary)',
              whiteSpace: 'pre-wrap',
              wordBreak: 'break-all',
            }}
            aria-label={`日志文件 ${fileOpen} 内容`}
          >
            {fileBody.text}
          </pre>
        </>
      )}
    </>
  );
}

/* ============================ ④ L2 规则自检 ============================ */

/**
 * [235 Phase 2] L2 窗口判读规则自检样本（§5.2.1）。
 * 这些是**规则参考样本，不是实时遥测**：Node Bridge 契约（Gate5 冻结、Session 0）
 * 不暴露 dCoreMiss / dL2Hits / dL2Miss 三项增量，本表仅用于逐条验证并展示
 * classifyL2Window 的判定口径；J6 跨引导验证严格保持 PREREQ / 待验证（S-02 冻结，
 * dCoreMiss>=1 / dL2Hits>0 / dL2Miss=0 三条真判据一字节不改）。
 */
const L2_RULE_SAMPLES: { caption: string; sample: L2TelemetrySample }[] = [
  {
    caption: '引导保护自禁用',
    sample: { dCoreMiss: 0, dL2Hits: 0, dL2Miss: 0, l2State: 0, l2Halt: 0, selfDisabled: true },
  },
  {
    caption: 'HALT 停机门',
    sample: { dCoreMiss: 0, dL2Hits: 0, dL2Miss: 0, l2State: 0, l2Halt: 1 },
  },
  {
    caption: 'L2 位门 / WBCOAL 互斥',
    sample: { dCoreMiss: 0, dL2Hits: 0, dL2Miss: 0, l2State: 0, l2Halt: 0, featureFlags: RB2F_WBCOAL },
  },
  {
    caption: '单卷门拦截',
    sample: { dCoreMiss: 0, dL2Hits: 0, dL2Miss: 0, l2State: 0, l2Halt: 0, featureFlags: RB2F_L2, attachedVolumeCount: 2 },
  },
  {
    caption: '块几何门拦截',
    sample: { dCoreMiss: 0, dL2Hits: 0, dL2Miss: 0, l2State: 0, l2Halt: 0, featureFlags: RB2F_L2, attachedVolumeCount: 1, blockSize: 8192 },
  },
  {
    caption: '懒加载待命',
    sample: { dCoreMiss: 0, dL2Hits: 0, dL2Miss: 0, l2State: 0, l2Halt: 0, featureFlags: RB2F_L2, attachedVolumeCount: 1, blockSize: 4096 },
  },
  {
    caption: 'Core 全命中内联',
    sample: { dCoreMiss: 0, dL2Hits: 0, dL2Miss: 0, l2State: 1, l2Halt: 0, featureFlags: RB2F_L2, attachedVolumeCount: 1, blockSize: 4096 },
  },
  {
    caption: 'J6 三条真判据满足',
    sample: { dCoreMiss: 8, dL2Hits: 16, dL2Miss: 0, l2State: 1, l2Halt: 0, featureFlags: RB2F_L2, attachedVolumeCount: 1, blockSize: 4096 },
  },
  {
    caption: '混合命中',
    sample: { dCoreMiss: 8, dL2Hits: 12, dL2Miss: 4, l2State: 1, l2Halt: 0, featureFlags: RB2F_L2, attachedVolumeCount: 1, blockSize: 4096 },
  },
  {
    caption: '哈希槽冷态填充',
    sample: { dCoreMiss: 8, dL2Hits: 0, dL2Miss: 16, l2State: 1, l2Halt: 0, featureFlags: RB2F_L2, attachedVolumeCount: 1, blockSize: 4096 },
  },
];

export function L2RulePanel() {
  return (
    <ul className="flex flex-col gap-1.5 text-xs" aria-label="L2 窗口判读规则对照表">
      {L2_RULE_SAMPLES.map(({ caption, sample }) => {
        const verdict = classifyL2Window(sample);
        return (
          <li
            key={caption}
            className="flex flex-wrap items-baseline gap-x-3 gap-y-0.5 border-b pb-1"
            style={{ borderColor: 'var(--rbc-border)' }}
          >
            <span style={{ color: 'var(--rbc-text-tertiary)', minWidth: 132 }}>{caption}</span>
            <span style={{ color: 'var(--rbc-accent)' }}>{verdict.badgeText}</span>
            <span className="flex-1" style={{ color: 'var(--rbc-text-secondary)' }}>
              {verdict.detailText}
            </span>
            <span className="font-mono" style={{ color: 'var(--rbc-text-tertiary)' }}>
              {verdict.state}
            </span>
          </li>
        );
      })}
    </ul>
  );
}

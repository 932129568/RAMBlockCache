import { useRef, useState } from 'react';
import { useQuery } from '@tanstack/react-query';
import { RB_LOG_LEVEL } from '@protocol/constants';
import type { RbEventRec } from '@protocol/types';
import { useDriverStore } from '@state/driver-store';
import { useChannels } from '@state/trace-store';
import { toast } from '@state/toast-store';
import IoctlMatrix from '@components/IoctlMatrix';
import { Badge, Button, Icons, PageHeader } from '@components/ui';
import { deriveDiagnosticVerdict } from './diagnostics-facts';
import { ArchivePanel, EventPanel, L2RulePanel, LogPanel } from './diagnostics-panels';

/**
 * 诊断页 —— 回答「出问题时查什么」，与状态页（现在健不健康）、收益页（攒了多少）
 * 严格分工。只放可观测性三件套：通道 / 事件 / 日志，外加跨重启的落盘副本。
 *
 * 版式（2026-11-21）：
 *   首屏 Tier 2 —— 一句话结论 + 四个计数（通道样本 / 失败 / 超 SLO / ERROR 日志）
 *                  + 段内跳转。结论的优先级在 diagnostics-facts.ts 里，一字未改。
 *   正文四段 —— 通道（IOCTL 点阵）/ 事件 / 日志 / 落盘，全部 Tier 3 背板。
 *   末段折叠 —— L2 窗口判读规则自检收进 `<details>`：它是**规则参考**，
 *               不是实时遥测，不该和真数据抢版面。
 *
 * 数据层纪律：查询键、轮询节奏（500ms / 失败退避 4s / 后台 5s）、游标自愈、
 * 日志虚拟滚动的行高与 overscan 全部保持原样，本轮只动呈现层。
 */

const SECTIONS = [
  { id: 'diag-channels', label: '通道' },
  { id: 'diag-events', label: '事件' },
  { id: 'diag-log', label: '日志' },
  { id: 'diag-archive', label: '落盘' },
] as const;

export default function DiagnosticsPage() {
  const transport = useDriverStore((s) => s.transport);
  const reportError = useDriverStore((s) => s.reportError);
  const reportSuccess = useDriverStore((s) => s.reportSuccess);

  /* 唯一一条通道订阅：结论段的判定与矩阵的渲染消费同一份快照，不会出现
   * "结论说全部正常、矩阵里却有一个红点"这种自相矛盾的画面。 */
  const channels = useChannels();

  const cursorRef = useRef(0);
  const [events, setEvents] = useState<RbEventRec[]>([]);

  const eventsQuery = useQuery({
    queryKey: ['rb', 'events'],
    queryFn: async () => {
      const result = await transport.getEvents({
        Cursor: cursorRef.current,
        MaxCount: 64,
      });
      if (!result.ok) {
        reportError(result.error);
        throw new Error(result.error.message);
      }
      reportSuccess();
      const list = result.value;
      if (list.Count > 0) {
        // [功能打磨 2026-10-31] 驱动重启自愈：Seq 回退（新批次首条 ≤ 已消费游标）
        // 说明驱动侧环已重置——丢弃旧缓存、游标归零重放，否则事件永远为空。
        const restarted = (list.Items[0]?.Seq ?? Infinity) <= cursorRef.current;
        if (restarted) setEvents([]);
        cursorRef.current = list.Cursor;
        setEvents((prev) => (restarted ? list.Items : [...prev, ...list.Items]).slice(-200));
      } else if (list.Cursor < cursorRef.current) {
        // 环空且游标回退：同为重启痕迹，游标跟随驱动
        cursorRef.current = list.Cursor;
      }
      return list;
    },
    /* [CPU 2026-11-05] 事件轮询自适应：页面可见 500ms；不可见 5s（后台不占 CPU）；
     * 连续失败退避至 4s（桥接忙时减负），恢复后回 500ms。 */
    refetchInterval: (query) => {
      if (typeof document !== 'undefined' && document.hidden) return 5000;
      const fails = query.state.dataUpdateCount >= 0 && query.state.error ? 1 : 0;
      return fails ? 4000 : 500;
    },
    refetchIntervalInBackground: false,
    retry: 0,
  });

  /* [FEAT-LOGUI 2026-11-05] 落盘日志：驱动日志已由桥接 2s 增量写到
   * %ProgramData%\RAMBlockCache\logs\driver-YYYYMMDD.log（512 条环 × 96 字符的
   * 持久化副本）。此处提供"打开目录 / 列出历史文件 / 查看文件尾部"，
   * 把故障复盘从"手工找路径"降到一次点击。 */
  const logFilesQuery = useQuery({
    queryKey: ['rb', 'logs'],
    queryFn: async () => {
      const r = await fetch('/rb/logs');
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      return (await r.json()) as {
        dir: string;
        exists: boolean;
        files: { name: string; size: number; mtime: number }[];
      };
    },
    refetchInterval: 10000,
    retry: 1,
  });
  const [openFile, setOpenFile] = useState<string | null>(null);
  const logFileQuery = useQuery({
    queryKey: ['rb', 'logs', openFile],
    enabled: !!openFile,
    queryFn: async () => {
      const r = await fetch(`/rb/logs/${encodeURIComponent(openFile!)}`);
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      return (await r.json()) as { name: string; size: number; truncated: boolean; text: string };
    },
    retry: 0,
  });
  async function openLogDir(): Promise<void> {
    try {
      const r = await fetch('/rb/logs/open', { method: 'POST' });
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      const j = (await r.json()) as { ok: boolean; error?: string };
      /* [FIX 2026-11-13] 失败原因归为 IOCTL_FAILED 而不是 UNREACHABLE：
       * driver-store.reportError 只在 UNREACHABLE / DRIVER_ABSENT 时把全局
       * phase 改成 offline。而「打开资源管理器失败」跟驱动连通性无关——旧代码
       * 会因此把整个控制台闪成离线态（下一次 1s 统计轮询又翻回在线），
       * 用户看到的是莫名其妙的断连横幅。 */
      if (!j.ok) reportError({ code: 'IOCTL_FAILED', message: j.error ?? '打开失败' });
    } catch (e) {
      reportError({ code: 'IOCTL_FAILED', message: `打开日志目录失败：${(e as Error).message}` });
    }
  }

  const logQuery = useQuery({
    queryKey: ['rb', 'log'],
    queryFn: async () => {
      const result = await transport.getLog();
      if (!result.ok) {
        reportError(result.error);
        throw new Error(result.error.message);
      }
      reportSuccess();
      return result.value;
    },
    refetchInterval: false,
    retry: 0,
  });

  const logs = logQuery.data?.Items ?? [];

  const [exporting, setExporting] = useState(false);
  async function exportBundle() {
    setExporting(true);
    try {
      const [cfg, stats, log, ev] = await Promise.all([
        transport.getConfig(),
        transport.getStats(),
        transport.getLog(),
        transport.getEvents({ Cursor: 0, MaxCount: 64 }),
      ]);
      const bundle = {
        exportedAt: new Date().toISOString(),
        source: 'web-console/diagnostics-export',
        config: cfg.ok ? cfg.value : { error: cfg.error.message },
        stats: stats.ok ? stats.value : { error: stats.error.message },
        log: log.ok ? log.value : { error: log.error.message },
        events: ev.ok ? ev.value : { error: ev.error.message },
      };
      const blob = new Blob([JSON.stringify(bundle, null, 2)], { type: 'application/json' });
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = `rbc-diagnostics-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, '')}.json`;
      a.click();
      URL.revokeObjectURL(url);
      toast('ok', '诊断快照已导出', 'JSON 已下载到本地');
    } catch (e) {
      toast('danger', '导出失败', e instanceof Error ? e.message : String(e));
    } finally {
      setExporting(false);
    }
  }

  const errLogs = logs.filter((l) => l.Level === RB_LOG_LEVEL.ERROR).length;
  const verdict = deriveDiagnosticVerdict(channels, errLogs);

  return (
    <div className="flex flex-col gap-6">
      <PageHeader
        title="诊断"
        desc="通道健康 / 操作事件 / 驱动日志——前端埋点 + 驱动侧双视角"
        actions={
          <>
            <Badge tone={verdict.tone}>{verdict.badge}</Badge>
            <Button
              tone="ghost"
              ariaLabel="复制诊断摘要到剪贴板"
              onClick={() => {
                const summary = [
                  `RAMBlockCache V11.0.300 诊断摘要 (${new Date().toISOString()})`,
                  `状态: ${verdict.badge} - ${verdict.text}`,
                  `通道样本: ${verdict.called}/${channels.length} | 失败: ${verdict.failed} | 超SLO: ${verdict.breached} | ERROR日志: ${errLogs}`,
                ].join('\n');
                void navigator.clipboard?.writeText(summary).then(
                  () => toast('ok', '已复制诊断摘要'),
                  () => toast('warn', '复制失败', '当前环境不支持剪贴板写入'),
                );
              }}
            >
              复制摘要
            </Button>
            <Button
              tone="secondary"
              icon={<Icons.download size={14} />}
              onClick={() => void exportBundle()}
              disabled={exporting}
            >
              {exporting ? '导出中…' : '导出诊断快照'}
            </Button>
          </>
        }
      />

      {/* 首屏：一句话结论 + 四个计数 + 段内跳转。Tier 2 叙事玻璃。 */}
      <section className="rbc-tier-2 p-5" data-testid="diag-hero">
        <p className="text-sm leading-relaxed" style={{ color: 'var(--rbc-text-primary)' }}>
          {verdict.text}
        </p>
        <div className="mt-4 grid grid-cols-2 gap-3 sm:grid-cols-4" data-testid="diag-counters">
          <div>
            <div className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
              通道样本
            </div>
            <div className="font-mono text-lg" style={{ color: 'var(--rbc-text-primary)' }}>
              {verdict.called}/{channels.length}
            </div>
          </div>
          <div>
            <div className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
              失败通道
            </div>
            <div
              className="font-mono text-lg"
              style={{ color: verdict.failed > 0 ? 'var(--rbc-danger-fg)' : 'var(--rbc-text-primary)' }}
            >
              {verdict.failed}
            </div>
          </div>
          <div>
            <div className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
              超 SLO
            </div>
            <div className="font-mono text-lg" style={{ color: 'var(--rbc-text-primary)' }}>
              {verdict.breached}
            </div>
          </div>
          <div>
            <div className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
              ERROR 日志
            </div>
            <div
              className="font-mono text-lg"
              style={{ color: errLogs > 0 ? 'var(--rbc-danger-fg)' : 'var(--rbc-text-primary)' }}
            >
              {errLogs}
            </div>
          </div>
        </div>
        <nav className="mt-4 flex flex-wrap gap-2" aria-label="诊断段内跳转">
          {SECTIONS.map((s) => (
            <a
              key={s.id}
              href={`#${s.id}`}
              className="rbc-input text-xs"
              style={{ color: 'var(--rbc-accent)' }}
            >
              {s.label}
            </a>
          ))}
        </nav>
      </section>

      {/* 通道：IOCTL 点阵 */}
      <section className="rbc-section" id="diag-channels" style={{ scrollMarginTop: 24 }}>
        <div className="rbc-section-head">
          <span className="rbc-kicker">通道 · IOCTL 健康点阵</span>
          <span className="rbc-section-note">最近 32 样本 P50/P95 · SLO 违约扫光</span>
        </div>
        <div className="rbc-tier-3 p-4" data-testid="diag-channels">
          <IoctlMatrix items={channels} />
        </div>
      </section>

      {/* 事件：长操作的阶段进度（卸载回写 / L2 重建） */}
      <section className="rbc-section" id="diag-events" style={{ scrollMarginTop: 24 }}>
        <div className="rbc-section-head">
          <span className="rbc-kicker">事件 · 操作进度</span>
          <span className="rbc-section-note">500ms 游标增量轮询 · 已缓存 {events.length} 条</span>
        </div>
        <div className="rbc-tier-3 p-4" data-testid="diag-events">
          <EventPanel
            events={events}
            isPending={eventsQuery.isPending}
            isError={eventsQuery.isError}
            errorMessage={(eventsQuery.error as Error | null)?.message ?? null}
          />
        </div>
      </section>

      {/* 日志：驱动环形缓冲。筛选与动作在正文顶部工具条。 */}
      <section className="rbc-section" id="diag-log" style={{ scrollMarginTop: 24 }}>
        <div className="rbc-section-head">
          <span className="rbc-kicker">日志 · 驱动环形缓冲</span>
          <span className="rbc-section-note">
            {logs.length > 0 ? `${logs.length} 条 · 内存环` : '内存环（重启即清空）'}
          </span>
        </div>
        <div className="rbc-tier-3 p-4" data-testid="diag-log">
          <LogPanel
            logs={logs}
            isPending={logQuery.isPending}
            isError={logQuery.isError}
            errorMessage={(logQuery.error as Error | null)?.message ?? null}
            onRefresh={() => void logQuery.refetch()}
            onOpenDir={() => void openLogDir()}
          />
        </div>
      </section>

      {/* 落盘历史：内存环重启即空，这是唯一跨重启来源 */}
      <section className="rbc-section" id="diag-archive" style={{ scrollMarginTop: 24 }}>
        <div className="rbc-section-head">
          <span className="rbc-kicker">落盘 · 跨重启保留</span>
          <span className="rbc-section-note">
            {/* 目录是 Windows 绝对路径（反斜杠不是断行点），必须截断，否则在 703px 下
                会把整个 section-head 撑出横向滚动。完整路径见 title 提示。 */}
            {logFilesQuery.data ? (
              <span
                className="truncate"
                style={{ display: 'inline-block', maxWidth: '42vw', verticalAlign: 'bottom' }}
                title={logFilesQuery.data.dir}
              >
                {logFilesQuery.data.exists ? logFilesQuery.data.dir : '目录尚未创建'}
              </span>
            ) : (
              '桥接 2s 增量写入'
            )}
          </span>
        </div>
        <div className="rbc-tier-3 p-4" data-testid="diag-archive">
          <ArchivePanel
            files={logFilesQuery.data?.files}
            filesPending={logFilesQuery.isPending}
            fileOpen={openFile}
            filePending={logFileQuery.isPending}
            fileError={(logFileQuery.error as Error | null)?.message ?? null}
            fileBody={logFileQuery.data}
            onToggle={(name) => setOpenFile(openFile === name ? null : name)}
          />
        </div>
      </section>

      {/* L2 窗口判读规则自检（§5.2.1）：规则参考，不是实时遥测；
          J6 仍为 PREREQ / 待验证（S-02 冻结）。→ Progressive Disclosure */}
      <details className="rbc-tier-3 p-4" data-testid="diag-l2">
        <summary className="flex cursor-pointer flex-wrap items-baseline justify-between gap-2 text-sm">
          <span style={{ color: 'var(--rbc-text-primary)' }}>L2 · 窗口判读规则自检</span>
          <span className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
            示例样本驱动 · 非实时遥测 · J6 = PREREQ / 待验证（S-02 冻结）
          </span>
        </summary>
        <div className="mt-3">
          <L2RulePanel />
        </div>
      </details>
    </div>
  );
}

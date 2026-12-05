import { useEffect, useState } from 'react';
import { useQuery, useQueryClient } from '@tanstack/react-query';
import { useForm } from 'react-hook-form';
import type { RbConfig } from '@protocol/types';
import { useDriverStore } from '@state/driver-store';
import { confirmDialog } from '@state/confirm-store';
import { toast } from '@state/toast-store';
import { Badge, Button, Icons, PageHeader, Skeleton } from '@components/ui';
import { configFieldLabel, describeDiff, diffConfig } from './config-diff';
import {
  commitSequentialEngineSettings,
  PartialSettingsCommitError,
} from '../../bridge/config-orchestrator';
import { BLOCK_SIZES, TOC } from './settings-schema';
import type { RbfeatState } from './settings-features';
import { BootSection, CommonSection, FeaturesSection, MemorySection, WritebackSection } from './settings-sections';

/**
 * 设置页 —— 左锚点目录 + 5 组卡片 + 底部悬浮保存条（2026-11-21 重构）
 *
 * 为什么再改一次结构
 * ----------------
 * 上一版虽然按"用户心智顺序"分成了 8 段，但仍是**单列超长表单**（966 行）：
 * 日常三件套（总开关/读缓存/写缓存）与高危项（回写、脏水位、L2、排除集）
 * 等重排列，改一个开关要滚 3 屏才能点到保存。
 *
 * 本版三件事：
 *   ① 左 180px 固定锚点目录 —— 任何分组一跳即达；
 *   ② 5 组卡片，日常在前、高危在后；高阶项折叠（Progressive Disclosure），
 *      折叠标题上直接写「展开会看到什么 + 影响预估」；
 *   ③ 底部 Tier 1 悬浮保存条，带**逐字段 diff 预览**（改前只显示"有未保存修改"）。
 *
 * 数据纪律（原样保留，勿动）
 * ------------------------
 *  - SET_CONFIG 是**全量结构回写**：以 GET_CONFIG 原文为基底做读改写，
 *    只放开安全字段；未放开字段原样带回（BUG-3）。
 *  - 轮询数据只在"无未保存修改"时灌入表单（BUG-1）：否则 5s 一次 reset 会把
 *    用户正在编辑的值清空。
 *  - 保存后**回读核对**请求值 vs 生效值（R19）：驱动对多处字段静默 clamp，
 *    Status=0 不等于按请求生效。
 */
export default function SettingsPage() {
  const transport = useDriverStore((s) => s.transport);
  const queryClient = useQueryClient();
  const [result, setResult] = useState<{ ok: boolean; text: string } | null>(null);
  const [saving, setSaving] = useState(false);

  const configQuery = useQuery({
    queryKey: ['rb', 'config'],
    queryFn: async () => {
      const r = await transport.getConfig();
      if (!r.ok) throw new Error(r.error.message);
      return r.value;
    },
    refetchInterval: 5000,
    refetchIntervalInBackground: false,
    retry: 0,
  });

  const form = useForm<RbConfig>();

  /* [99 §3] RB2 Features\Flags 热开关（写注册表 + RB2_IOCTL_REFRESH，不经 SET_CONFIG） */
  const [rbfeat, setRbfeat] = useState<RbfeatState>(null);
  const [rbfeatBusy, setRbfeatBusy] = useState<string | undefined>(undefined);
  const loadRbfeat = (): void => {
    fetch('/rb/rbfeat', { signal: AbortSignal.timeout(8000) })
      .then((r) => {
        if (!r.ok) throw new Error(`HTTP ${r.status}`);
        return r.json();
      })
      .then((d) =>
        setRbfeat({
          stats: d.stats ?? null,
          l2: String(d.l2 ?? ''),
          excl: String(d.excl ?? ''),
          exe: String(d.exe ?? ''),
        }),
      )
      .catch(() => setRbfeat(null));
  };
  useEffect(() => {
    loadRbfeat();
  }, []);
  const setFlag = (name: string, on: boolean) => {
    setRbfeatBusy(name);
    fetch('/rb/rbfeat', {
      signal: AbortSignal.timeout(8000),
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify({ name, on }),
    })
      .then((r) => {
        if (!r.ok) throw new Error(`HTTP ${r.status}`);
        return r.json();
      })
      .then((d) => {
        if (d.code !== 0) toast('danger', `RB2 ${name} 切换失败`, String(d.out ?? '').slice(0, 160));
        loadRbfeat();
      })
      .catch((e) => toast('danger', 'RB2 切换请求失败', String(e)))
      .finally(() => setRbfeatBusy(undefined));
  };

  /* 配置首次到达（或刷新）→ reset 进 RHF（dirty 基线随之更新） */
  useEffect(() => {
    if (configQuery.data && !form.formState.isDirty) form.reset(configQuery.data);
  }, [configQuery.data, form]);

  const dirty = form.formState.isDirty;
  const values = form.watch();
  const cfg = configQuery.data;

  const onSaved = form.handleSubmit(async (submitValues) => {
    /* [240 / 239 sec 4.3] R6 边界门：选择器只给五档，但 SET_CONFIG 是全量结构写，
     * 陈旧表单值/重放请求/未来字段都不能把 131072 推给驱动。 */
    if (!BLOCK_SIZES.includes(submitValues.BlockSize)) {
      form.setError('BlockSize', {
        message: '块大小仅允许 4K/8K/16K/32K/64K；131072 按红线 R6 永久禁用',
      });
      return;
    }
    if (submitValues.DirtyLowPct > submitValues.DirtyHighPct) {
      form.setError('DirtyLowPct', { message: '低水位必须 ≤ 高水位' });
      return;
    }
    const okGo = await confirmDialog({
      title: '确认保存设置？',
      body: 'SET_CONFIG 为全量结构回写：未在表单中放开的字段将按当前驱动值原样写回。',
    });
    if (!okGo) return;
    setSaving(true);
    setResult(null);
    /* [BUG-3] RHF 只含已注册字段；未注册字段若缺失，桥接 u32(undefined)=0 会清零。
     * 以驱动原文为基底合并，兑现"未放开字段原样写回"。 */
    const payload: RbConfig = { ...(configQuery.data as RbConfig), ...submitValues };
    try {
      await commitSequentialEngineSettings((fullCfg) => transport.setConfig(fullCfg), {
        config: payload,
        bootCfg: bootCfgQuery.data
          ? {
              AutoAttach: bootCfgQuery.data.AutoAttach ? 1 : 0,
              ResumeOnBoot: bootCfgQuery.data.ResumeOnBoot ? 1 : 0,
            }
          : undefined,
      });
    } catch (err) {
      const msg = err instanceof Error ? err.message : String(err);
      const partialApplied = err instanceof PartialSettingsCommitError && err.engineConfigApplied;
      const latest = await transport.getConfig().catch(() => null);
      if (latest?.ok) {
        form.reset(latest.value);
      }
      const detail = partialApplied
        ? `引擎核心配置已写入生效，但后续同步失败：${msg}`
        : `保存失败：${msg}`;
      setResult({ ok: false, text: detail });
      toast('danger', partialApplied ? '部分配置同步失败' : '设置保存失败', detail);
      return;
    } finally {
      setSaving(false);
    }
    /* [R19] 回读核对：Status=0 只说明驱动收下了写入，多处字段会被静默 clamp。
     * 旧实现无条件提示「已保存」，等于替驱动担保了它没承诺的事。 */
    let applied: RbConfig | null = null;
    try {
      const rb = await transport.getConfig();
      if (rb.ok) applied = rb.value;
    } catch {
      /* 下面统一处理：applied 仍为 null ⇒ 判定为"无法确认" */
    }
    await queryClient.invalidateQueries({ queryKey: ['rb', 'config'] });

    if (!applied) {
      setResult({
        ok: false,
        text: '驱动已接受写入（Status=0），但配置回读失败：无法确认实际生效值，请点「刷新」核对后再依赖这些设置',
      });
      toast('warn', '设置已写入，生效值未确认', '回读失败，请手动核对');
      return;
    }

    const diffs = diffConfig(payload, applied);
    if (diffs.length === 0) {
      setResult({ ok: true, text: '已保存，回读核对通过：驱动实际生效值与请求完全一致' });
      toast('ok', '设置已保存', '回读核对一致');
      return;
    }
    setResult({
      ok: false,
      text: `已写入，但驱动实际生效值与请求不一致（${diffs.length} 项）：\n${describeDiff(diffs)}`,
    });
    toast('warn', `设置已写入，但有 ${diffs.length} 项被驱动调整`, '详见保存条内的逐项对照');
  });

  /* [USER-REQ 2026-11-05] 开机行为：独立 IOCTL 0x80A，不属于 RB_CONFIG（协议冻结）。
   * 默认 AutoAttach=0 / ResumeOnBoot=1：开机不自动全开，只恢复上次手动加速过的卷。 */
  const bootCfgQuery = useQuery({
    queryKey: ['rb', 'bootcfg'],
    queryFn: async () => {
      const r = await fetch('/rb/bootcfg', { signal: AbortSignal.timeout(8000) }).catch((e: unknown) => {
        throw new Error(`读取开机策略失败：${e instanceof Error ? e.message : String(e)}`);
      });
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      return (await r.json()) as { AutoAttach: number; ResumeOnBoot: number; ResumeLetters: string };
    },
    retry: 1,
  });
  const [bootBusy, setBootBusy] = useState(false);
  async function setBootPolicy(next: { AutoAttach?: number; ResumeOnBoot?: number }): Promise<void> {
    setBootBusy(true);
    try {
      const r = await fetch('/rb/bootcfg', {
        method: 'POST',
        headers: { 'content-type': 'application/json' },
        body: JSON.stringify(next),
      });
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      const j = (await r.json()) as { ok?: boolean; error?: string };
      if (j.ok) toast('ok', '开机策略已更新', '下次开机生效');
      else toast('danger', '更新失败', j.error ?? '未知错误');
      await bootCfgQuery.refetch();
    } catch (e) {
      toast('danger', '更新失败', (e as Error).message);
    } finally {
      setBootBusy(false);
    }
  }

  const posture = cfg
    ? [
        cfg.Enabled === 1 ? '缓存已启用' : '缓存已关闭（全局旁路）',
        cfg.ReadCacheEnabled === 1 ? '读缓存开' : '读缓存关',
        cfg.WriteCacheEnabled === 1 ? '写缓存开' : '写缓存关',
        cfg.WriteBack === 1 ? '回写' : '直写',
        `块 ${cfg.BlockSize / 1024} KB`,
        cfg.AutoMemory === 1
          ? cfg.CacheSizeMB > 0
            ? `自动预算（上限 ${cfg.CacheSizeMB} MB）`
            : '自动预算（不设上限）'
          : `固定 ${cfg.CacheSizeMB} MB`,
      ].join(' · ')
    : null;

  /** 待写入的差异（表单值 vs 驱动当前值），供保存条预览 */
  const pendingDiffs = dirty && cfg ? diffConfig(values, cfg) : [];

  if (configQuery.isPending) {
    return (
      <div className="flex flex-col gap-4" aria-busy>
        <PageHeader title="设置" desc="缓存引擎全局设置" />
        {[0, 1, 2].map((i) => (
          <div key={i} className="rbc-card flex flex-col gap-3">
            <Skeleton w="30%" h={12} />
            <Skeleton w="65%" h={14} />
            <Skeleton w="55%" h={14} />
          </div>
        ))}
      </div>
    );
  }

  if (configQuery.isError) {
    return (
      <div className="flex flex-col gap-4">
        <PageHeader title="设置" desc="缓存引擎全局设置" />
        <div role="alert" className="rbc-card flex flex-col items-start gap-2 p-5" style={{ borderColor: 'var(--rbc-danger-border)' }}>
          <span className="text-sm" style={{ color: 'var(--rbc-danger-fg)' }}>
            配置读取失败
          </span>
          <span className="text-xs" style={{ color: 'var(--rbc-text-secondary)' }}>
            {(configQuery.error as Error).message}
          </span>
          <Button tone="secondary" icon={<Icons.refresh size={14} />} onClick={() => void configQuery.refetch()}>
            重试
          </Button>
        </div>
      </div>
    );
  }

  return (
    <div className="flex flex-col gap-4">
      <PageHeader
        title="设置"
        desc="缓存引擎全局设置——改动需点底部「应用」才写入驱动"
        actions={
          <>
            {dirty && <Badge tone="warn">有未保存修改</Badge>}
            <Badge tone="neutral">{configQuery.isFetching ? '查询中…' : '每 5s 查询'}</Badge>
          </>
        }
      />

      {/* [V11.0.300] 一键策略预设（仅填充表单待确认，不直接写盘，需点保存生效） */}
      {cfg && (
        <div className="rbc-tier-3 flex flex-wrap items-center gap-2 px-3 py-2 text-xs">
          <span style={{ color: 'var(--rbc-text-secondary)' }}>策略预设：</span>
          <Button
            tone="ghost"
            onClick={() => form.reset({ ...values, Enabled: 1, ReadCacheEnabled: 1, WriteCacheEnabled: 0, WriteBack: 0, AutoMemory: 1 })}
          >
            安全直写
          </Button>
          <Button
            tone="ghost"
            onClick={() => form.reset({ ...values, Enabled: 1, ReadCacheEnabled: 1, WriteCacheEnabled: 1, WriteBack: 1, AutoMemory: 1, ParallelFlush: 4 })}
          >
            高性能回写
          </Button>
          <Button
            tone="ghost"
            onClick={() => form.reset({ ...values, Enabled: 1, ReadCacheEnabled: 1, WriteCacheEnabled: 0, WriteBack: 0, AutoMemory: 0, CacheSizeMB: 512 })}
          >
            低内存省电 (512MB)
          </Button>
        </div>
      )}

      {posture && (
        <p className="rbc-fade-up text-sm" style={{ color: 'var(--rbc-text-secondary)' }}>
          当前姿态：{posture}
        </p>
      )}

      <form onSubmit={onSaved} className="flex flex-col gap-4" aria-label="缓存设置表单">
        <div className="flex items-start gap-4">
          {/* ---------- 左锚点目录（180px，随页面 sticky） ---------- */}
          <nav
            data-testid="settings-toc"
            aria-label="设置分组目录"
            className="sticky top-0 hidden w-[180px] shrink-0 flex-col gap-1 lg:flex"
          >
            <span className="rbc-kicker mb-1">分组</span>
            {TOC.map((t, i) => (
              <a
                key={t.id}
                href={`#${t.id}`}
                data-testid="settings-toc-link"
                className="rbc-nav-item !px-2 !py-1.5 text-xs"
              >
                <span className="font-mono text-[10px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
                  {String(i + 1).padStart(2, '0')}
                </span>
                {t.label}
              </a>
            ))}
            <p className="mt-2 text-[10px] leading-relaxed" style={{ color: 'var(--rbc-text-tertiary)' }}>
              日常项在前；回写、L2、排除集等高风险项集中在后两组，高阶参数默认折叠。
            </p>
          </nav>

          <div className="flex min-w-0 flex-1 flex-col gap-4">
            {/* 五个分组正文放在 settings-sections.tsx，页面只保留取数/保存/锚点 */}
            <CommonSection form={form} />
            <MemorySection form={form} cfg={cfg!} />
            <WritebackSection form={form} />
            <FeaturesSection
              cfg={cfg!}
              rbfeat={rbfeat}
              busy={rbfeatBusy}
              onToggle={setFlag}
              reload={loadRbfeat}
            />
            <BootSection
              bootCfg={bootCfgQuery.data}
              busy={bootBusy}
              onBoot={(next) => void setBootPolicy(next)}
            />
          </div>
        </div>

        {/* ---------- 底部悬浮保存条（Tier 1） ---------- */}
        <div
          data-testid="settings-savebar"
          className="rbc-tier-1 sticky bottom-0 z-30 flex flex-col gap-2 px-3 py-2.5"
        >
          <div className="flex flex-wrap items-center gap-3">
            <Button type="submit" tone="primary" disabled={!dirty || saving}>
              {saving ? '保存中…' : '应用'}
            </Button>
            <Button tone="secondary" disabled={!dirty || saving} onClick={() => form.reset(configQuery.data)}>
              还原
            </Button>
            {dirty ? (
              <span className="text-xs" style={{ color: 'var(--rbc-warning-fg)' }}>
                将写入 {pendingDiffs.length} 项变更（共 {Object.keys(values).length} 个已注册字段）
              </span>
            ) : (
              <span className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
                表单与驱动当前值一致
              </span>
            )}
            {result && (
              <span
                role="status"
                className="text-xs"
                style={{
                  color: result.ok ? 'var(--rbc-success-fg)' : 'var(--rbc-danger-fg)',
                  whiteSpace: 'pre-line',
                }}
              >
                {result.text}
              </span>
            )}
          </div>

          {pendingDiffs.length > 0 && (
            <details className="rbc-tier-3 px-2.5 py-2">
              <summary className="cursor-pointer select-none text-[11px]" style={{ color: 'var(--rbc-text-secondary)' }}>
                差异预览（{pendingDiffs.length} 项）
              </summary>
              <ul className="mt-2 flex flex-col gap-0.5 text-[11px]" style={{ color: 'var(--rbc-text-tertiary)' }}>
                {pendingDiffs.map((d) => (
                  <li key={d.field} className="font-mono">
                    {configFieldLabel(d.field)}：{String(d.got)} → <b style={{ color: 'var(--rbc-accent)' }}>{String(d.want)}</b>
                  </li>
                ))}
              </ul>
            </details>
          )}
        </div>
      </form>
    </div>
  );
}

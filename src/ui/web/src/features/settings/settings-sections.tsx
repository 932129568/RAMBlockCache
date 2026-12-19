/**
 * 设置页的 5 个分组正文（2026-11-21 从 SettingsPage.tsx 拆出）。
 *
 * 为什么拆：分组正文是**纯展示 + 表单绑定**，页面本身只该负责"取数 / 保存 /
 * 锚点 / 保存条"。搬走之后 SettingsPage 从 966 行降到 300 行量级，分组顺序
 * 与折叠层级一眼可见。
 *
 * 纪律：所有字段**必须**保留 register 或 Controller 绑定（name= / aria-label），
 * SettingsPage.contract.test.tsx 会逐个核对 19 个可编辑字段；这里丢一个，
 * tsc 不会报错，只会表现为"这个开关点了没反应"。
 */

import { useEffect, useState } from 'react';
import { Controller, type UseFormReturn } from 'react-hook-form';
import type { RbConfig } from '@protocol/types';
import { Badge, Button, Toggle } from '@components/ui';
import { BLOCK_SIZES } from './settings-schema';
import { Advanced, Num, Row, SectionCard, Select } from './settings-primitives';
import {
  ExclManager,
  FeatureFlags,
  InternalState,
  L2Manager,
  type RbfeatState,
} from './settings-features';

/* ============================ 01 常用开关与场景预设 ============================ */

export function applySettingsPreset(form: UseFormReturn<RbConfig>, patch: Partial<RbConfig>): void {
  for (const [field, value] of Object.entries(patch)) {
    form.setValue(field as keyof RbConfig, value, { shouldDirty: true });
  }
}

export function CommonSection({ form }: { form: UseFormReturn<RbConfig> }) {
  return (
    <SectionCard id="sec-common" index={1} kicker="常用开关与场景预设" note="日常只动这一组">
      <div className="rbc-tier-3 flex flex-col gap-2 px-3 py-2.5">
        <span className="text-[11px]" style={{ color: 'var(--rbc-text-secondary)' }}>
          场景预设（只改表单，点底部「应用」才写驱动）
        </span>
        <div className="flex flex-wrap gap-2">
          <Button
            tone="ghost"
            onClick={() => applySettingsPreset(form, { Enabled: 1, ReadCacheEnabled: 1, WriteCacheEnabled: 0, WriteBack: 0 })}
          >
            只读加速
          </Button>
          <Button
            tone="ghost"
            onClick={() => applySettingsPreset(form, { Enabled: 1, ReadCacheEnabled: 1, WriteCacheEnabled: 1, WriteBack: 0 })}
          >
            读写 · 直写（断电安全）
          </Button>
          <Button
            tone="ghost"
            onClick={() => applySettingsPreset(form, { Enabled: 1, ReadCacheEnabled: 1, WriteCacheEnabled: 1, WriteBack: 1 })}
          >
            读写 · 回写（低写延迟）
          </Button>
        </div>
        <span className="text-[11px] leading-relaxed" style={{ color: 'var(--rbc-text-tertiary)' }}>
          回写的代价：写入先进缓存即返回，异常断电时最近未落盘的数据可能丢失（窗口由回写间隔与脏水位共同决定）。
        </span>
      </div>

      <Row
        label="总开关 Enabled"
        hint="缓存引擎总开关：关闭后所有读写直接访问磁盘（全局旁路），所有缓存功能停用；重新开启即时生效，无需重启。"
      >
        <Controller
          control={form.control}
          name="Enabled"
          render={({ field }) => (
            <Toggle checked={field.value === 1} onChange={(b) => field.onChange(b ? 1 : 0)} ariaLabel="总开关 Enabled" />
          )}
        />
      </Row>
      <Row
        label="读缓存 ReadCacheEnabled"
        hint="读缓存：磁盘读到的数据存入内存，同一位置再次读取时直接从内存返回。重复读、程序启动、常用文件访问提速最明显，顺序大文件读取可达数倍提升。"
      >
        <Controller
          control={form.control}
          name="ReadCacheEnabled"
          render={({ field }) => (
            <Toggle checked={field.value === 1} onChange={(b) => field.onChange(b ? 1 : 0)} ariaLabel="读缓存 ReadCacheEnabled" />
          )}
        />
      </Row>
      <Row
        label="写缓存 WriteCacheEnabled"
        hint="写缓存：写请求经过缓存引擎。直写模式下写入即落盘；回写模式下写入先进缓存、后台落盘。关闭后写 I/O 完全旁路、不经过缓存。"
      >
        <Controller
          control={form.control}
          name="WriteCacheEnabled"
          render={({ field }) => (
            <Toggle checked={field.value === 1} onChange={(b) => field.onChange(b ? 1 : 0)} ariaLabel="写缓存 WriteCacheEnabled" />
          )}
        />
      </Row>
      <Select
        label="全局写模式 WriteBack"
        hint="直写：写入缓存的同时立即写盘，任何时刻断电/崩溃都不丢数据，写延迟与裸盘相当。回写：写入只需进入缓存即完成，后台按节奏合并落盘，写延迟大幅降低、写吞吐提升；代价是异常断电时最近几秒未落盘的数据可能丢失。每个卷可在「卷加速」页单独覆盖此全局设置。"
        options={[
          { value: 0, text: '直写（写入即落盘）' },
          { value: 1, text: '回写（写延迟更低）' },
        ]}
        {...form.register('WriteBack', { valueAsNumber: true })}
      />
    </SectionCard>
  );
}

/* ============================ 02 内存预算与块几何 ============================ */

export function MemorySection({ form, cfg }: { form: UseFormReturn<RbConfig>; cfg: RbConfig }) {
  return (
    <SectionCard id="sec-memory" index={2} kicker="内存预算与块几何" note="块大小硬锁 4K–64K">
      <Num
        label="缓存上限 CacheSizeMB (MB)"
        hint="缓存可占用的最大内存（MB）。「自动内存预算」开启时此值仅作为上限兜底，实际容量随系统可用内存动态伸缩；关闭时按此值固定分配。"
        min={0}
        max={1048576}
        {...form.register('CacheSizeMB', { valueAsNumber: true, min: 0, max: 1048576 })}
      />
      <Row
        label="自动内存预算 AutoMemory"
        hint="按系统实际可用内存自动伸缩缓存容量：内存紧张时自动让出内存给其他程序，空闲时自动扩展。日常使用推荐开启；专用缓存机可用固定值。"
      >
        <Controller
          control={form.control}
          name="AutoMemory"
          render={({ field }) => (
            <Toggle checked={field.value === 1} onChange={(b) => field.onChange(b ? 1 : 0)} ariaLabel="自动内存预算 AutoMemory" />
          )}
        />
      </Row>
      <Num
        label="保留内存 MemReserveMB (MB)"
        hint="为缓存引擎预留的内存池大小（MB），0=按物理内存容量自动适配。预留可避免高负载时缓存内存分配失败导致性能波动。"
        min={0}
        max={65536}
        {...form.register('MemReserveMB', { valueAsNumber: true, min: 0, max: 65536 })}
      />
      <Num
        label="可用内存占用上限 AutoUsePct %"
        hint="允许缓存占用的「系统可用内存」百分比上限。调高=缓存更大、命中更多；调低=给其他程序留更多内存余量。"
        min={10}
        max={95}
        {...form.register('AutoUsePct', { valueAsNumber: true, min: 10, max: 95 })}
      />
      <Select
        label="缓存块大小 BlockSize"
        hint="缓存引擎内部的数据块粒度（实际块=此值×16）。4K 小块适合随机小 I/O（数据库、程序加载、大量小文件）；64K 大块适合顺序大文件（视频剪辑、大文件拷贝）。切换免重启：引擎后台重建，重建期间缓存性能短暂回落。"
        options={[
          ...(BLOCK_SIZES.includes(cfg.BlockSize)
            ? []
            : [{ value: cfg.BlockSize, text: `${cfg.BlockSize / 1024} KB（当前值）` }]),
          ...BLOCK_SIZES.map((b) => ({ value: b, text: `${b / 1024} KB` })),
        ]}
        {...form.register('BlockSize', { valueAsNumber: true })}
      />
      <p className="text-[11px] leading-relaxed" style={{ color: 'var(--rbc-text-tertiary)' }}>
        只有 4K/8K/16K/32K/64K 五档；128K 按红线 R6 永久禁用（驱动白名单不含它，选了也会被静默回落）。
        实际块 = 档位 × 16，切换后引擎在卷级后台重建，期间缓存性能短暂回落。
      </p>
    </SectionCard>
  );
}

/* ============================ 03 回写与预取 ============================ */

export function WritebackSection({ form }: { form: UseFormReturn<RbConfig> }) {
  return (
    <SectionCard id="sec-writeback" index={3} kicker="回写与预取" note="直写模式下多数项不生效">
      <Num
        label="回写落盘间隔 FlushIntervalMs（毫秒，0=关闭）"
        hint="回写模式下，后台把缓存中的脏数据写回磁盘的周期（毫秒）。调小=落盘更频繁、断电时可能丢失的数据更少；调大=合并更充分、写入效率更高。0=关闭周期落盘（仅按脏水位触发）。直写模式没有脏数据，此项不生效。"
        min={0}
        max={600000}
        {...form.register('FlushIntervalMs', { valueAsNumber: true, min: 0, max: 600000 })}
      />
      <Num
        label="脏水位高 DirtyHighPct %"
        hint="脏数据占缓存容量的比例上限（%）。达到后驱动加速落盘，防止脏数据堆积过多、缩小断电丢失窗口。"
        min={15}
        max={99}
        {...form.register('DirtyHighPct', { valueAsNumber: true, min: 15, max: 99 })}
      />
      <Num
        label="脏水位低 DirtyLowPct %"
        hint="加速落盘进行到脏比例回落到此值（%）即停止冲刺（须低于高水位）。一冲一落形成滞后区间，避免落盘频繁启停。"
        min={5}
        max={89}
        {...form.register('DirtyLowPct', { valueAsNumber: true, min: 5, max: 89 })}
      />
      <Select
        label="回写落盘并行度 ParallelFlush"
        hint="回写脏数据落盘的并发路数。并行越高回写吞吐越高（最终受磁盘写入能力限制）；直写模式没有脏数据、不消费此参数；运行期修改即时生效。"
        options={[
          { value: 1, text: '1 路' },
          { value: 2, text: '2 路' },
          { value: 4, text: '4 路' },
          { value: 8, text: '8 路' },
          { value: 16, text: '16 路' },
          { value: 20, text: '20 路' },
          { value: 32, text: '32 路' },
        ]}
        {...form.register('ParallelFlush', { valueAsNumber: true })}
      />

      <Advanced
        title="高阶：回收 / 准入 / 预取 / 分页 I/O"
        impact="展开会看到 6 项；预取窗口与 TinyLFU 对内存占用和一次性大流量影响最大"
      >
        <Row
          label="空闲回收 IdleReclaimEnabled"
          hint="系统空闲时自动回收长期没有被访问的缓存块，把内存还给其他程序。"
        >
          <Controller
            control={form.control}
            name="IdleReclaimEnabled"
            render={({ field }) => (
              <Toggle checked={field.value === 1} onChange={(b) => field.onChange(b ? 1 : 0)} ariaLabel="空闲回收 IdleReclaimEnabled" />
            )}
          />
        </Row>
        <Num
          label="空闲回收阈值 IdleReclaimSec"
          hint="缓存块多久未被访问后视为「长期未使用」（秒），是空闲回收的判定阈值。"
          min={0}
          max={86400}
          {...form.register('IdleReclaimSec', { valueAsNumber: true, min: 0, max: 86400 })}
        />
        <Select
          label="TinyLFU 频率准入"
          hint="准入过滤器：内存压力下按「访问频率」决定新数据是否进缓存。开启后，一次性的大文件拷贝、杀毒扫描等顺序流量不再把常用热数据挤出缓存。"
          options={[
            { value: 0, text: '关闭' },
            { value: 1, text: '开启' },
          ]}
          {...form.register('TinyLFU', { valueAsNumber: true })}
        />
        <Row
          label="分页 IO 进缓存 CachePagingIo"
          hint="内存映射文件的读写（程序加载 DLL、映射大文件）也纳入缓存：提高这类文件的读取命中率。关闭时映射 I/O 直接读写磁盘、不占缓存。当前默认关闭是排障后的保守选择。"
        >
          <Toggle
            checked={!!form.watch('CachePagingIo')}
            onChange={(b) => form.setValue('CachePagingIo', b ? 1 : 0, { shouldDirty: true })}
            ariaLabel="CachePagingIo"
          />
        </Row>
        <Row
          label="预取引擎 ReadaheadEnabled"
          hint="预取引擎：检测到顺序读取模式时，提前把后续数据读入缓存。大文件拷贝、连续读取场景显著提速。"
        >
          <Toggle
            checked={!!form.watch('ReadaheadEnabled')}
            onChange={(b) => form.setValue('ReadaheadEnabled', b ? 1 : 0, { shouldDirty: true })}
            ariaLabel="ReadaheadEnabled"
          />
        </Row>
        <Num
          label="预取窗口 ReadaheadWindowKB (KB)"
          hint="每次预取向前多读的窗口大小（KB）。窗口越大顺序读越快，占用内存也越多。"
          min={64}
          max={4096}
          {...form.register('ReadaheadWindowKB', { valueAsNumber: true })}
        />
      </Advanced>

      {/* MaxCacheIoKB：注册表项，不进 RB_CONFIG（协议冻结），桥接也无通道 */}
      <div className="rbc-tier-3 px-3 py-2.5 text-[11px] leading-relaxed">
        <div className="flex flex-wrap items-baseline gap-2">
          <span style={{ color: 'var(--rbc-text-secondary)' }}>大块 IO 缓存门 MaxCacheIoKB</span>
          <Badge tone="neutral">未提供</Badge>
        </div>
        <p className="mt-1" style={{ color: 'var(--rbc-text-tertiary)' }}>
          驱动在 DriverEntry 读注册表 <code>Parameters\MaxCacheIoKB</code>（KB，默认 65536=64MB，
          钳位 8192–131072）后写一次；它不在 RB_CONFIG 里（协议冻结），桥接也没有读取通道，
          所以本页只说明位置与合法范围，不显示「当前值」、也不提供写入——猜一个数字比留空更危险。
          修改需改注册表并重启驱动。
        </p>
      </div>
    </SectionCard>
  );
}

/* ============================ 04 L2 与排除名单 ============================ */

export function FeaturesSection({
  cfg,
  rbfeat,
  busy,
  onToggle,
  reload,
}: {
  cfg: RbConfig;
  rbfeat: RbfeatState;
  busy: string | undefined;
  onToggle: (name: string, on: boolean) => void;
  reload: () => void;
}) {
  return (
    <SectionCard id="sec-features" index={4} kicker="L2 容器与排除名单" note="热生效写注册表，不经 SET_CONFIG">
      <FeatureFlags rbfeat={rbfeat} busy={busy} onToggle={onToggle} />
      <div className="mt-1 border-t pt-3" style={{ borderColor: 'var(--rbc-border)' }}>
        <L2Manager rbfeat={rbfeat} reload={reload} />
      </div>
      <div className="mt-1 border-t pt-3" style={{ borderColor: 'var(--rbc-border)' }}>
        <ExclManager rbfeat={rbfeat} reload={reload} />
      </div>
      <Advanced title="驱动回报的内部状态（只读）" impact="5 个字段，排查用，不随保存写回">
        <InternalState cfg={cfg} />
      </Advanced>
    </SectionCard>
  );
}

/* ============================ 05 开机策略与外观 ============================ */

export function BootSection({
  bootCfg,
  busy,
  failed,
  onRetry,
  onBoot,
}: {
  bootCfg: { AutoAttach: number; ResumeOnBoot: number; ResumeLetters: string } | undefined;
  busy: boolean;
  failed: boolean;
  onRetry: () => void;
  onBoot: (next: { AutoAttach?: number; ResumeOnBoot?: number }) => void;
}) {
  return (
    <SectionCard id="sec-boot" index={5} kicker="开机策略与外观" note="开机策略走独立 IOCTL 0x80A">
      {!bootCfg && (failed ? (
        <div className="flex flex-wrap items-center gap-2 text-sm" role="alert">
          开机策略暂时无法读取，当前设置未知。
          <Button tone="secondary" onClick={onRetry} disabled={busy}>重新读取开机策略</Button>
        </div>
      ) : <p role="status" className="text-sm">正在读取开机策略…</p>)}
      {bootCfg && <>
        <Row
          label="开机自动加速所有数据卷 AutoAttach"
          hint="开机自动加速所有数据卷（Windows 系统盘除外）。关闭时每次开机手动打开需要的卷。"
        >
          <Toggle
            checked={bootCfg.AutoAttach === 1}
            onChange={(b) => onBoot({ AutoAttach: b ? 1 : 0 })}
            ariaLabel="开机自动加速所有数据卷"
            disabled={busy}
          />
        </Row>
        <Row
          label="开机恢复上次加速的卷 ResumeOnBoot"
          hint="开机自动恢复上次加速过的卷（下方显示当前记录）。比「开机自动加速所有数据卷」更可控：只恢复你明确开启过的。"
        >
          <Toggle
            checked={bootCfg.ResumeOnBoot === 1}
            onChange={(b) => onBoot({ ResumeOnBoot: b ? 1 : 0 })}
            ariaLabel="开机恢复上次加速的卷"
            disabled={busy}
          />
        </Row>
        <p className="text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
          上次加速记录：
          {bootCfg.ResumeLetters ? bootCfg.ResumeLetters.split('').join('、') + ' 盘' : '（暂无——手动开启任一卷后自动记录）'}
        </p>
      </>}

      <div className="mt-1 border-t pt-3">
        <GlassAppearance />
      </div>
    </SectionCard>
  );
}

/* ============================ 液态玻璃外观（只读） ============================ */

/**
 * 「液态玻璃外观」在本构建里**没有用户开关**：透明度由 WPF 宿主的 DWM 亚克力
 * 与系统「透明效果」决定，动效由系统「减少动画」接管。所以这里只读展示
 * <html> 上的能力标记（由 useLiquidGlassPointer / useNativeGlassSync 写入），
 * 而不是画一个点了没用的开关。
 */
function GlassAppearance() {
  const [caps, setCaps] = useState({ transparent: false, dcomp: false, tier: '', polarity: '', reduce: false });

  useEffect(() => {
    const el = document.documentElement;
    setCaps({
      transparent: el.classList.contains('rbc-host-transparent'),
      dcomp: el.classList.contains('rbc-host-dcomp'),
      tier: el.dataset.rbcGlassTier ?? '',
      polarity: el.dataset.rbcApcaPolarity ?? '',
      reduce: window.matchMedia?.('(prefers-reduced-motion: reduce)').matches ?? false,
    });
  }, []);

  const items: Array<{ label: string; value: string }> = [
    { label: '宿主透色（rbc-host-transparent）', value: caps.transparent ? '已开' : '未开（浏览器直开或宿主未发桌面色）' },
    { label: '原生玻璃（rbc-host-dcomp）', value: caps.dcomp ? 'D3D11 + DComp 生效中' : '未开（走 CPU 水波退化路径）' },
    { label: '玻璃档位 rbcGlassTier', value: caps.tier || '（未标注）' },
    { label: '文字极性 rbcApcaPolarity', value: caps.polarity || '（未标注）' },
    { label: '减少动画', value: caps.reduce ? '系统已开启（动效归零）' : '未开启' },
  ];

  return (
    <div className="flex flex-col gap-2">
      <span className="text-[11px]" style={{ color: 'var(--rbc-text-secondary)' }}>
        液态玻璃外观（只读）
      </span>
      <dl className="grid grid-cols-1 gap-1.5 text-[11px] sm:grid-cols-2">
        {items.map((it) => (
          <div key={it.label} className="rbc-tier-3 px-2.5 py-1.5">
            <dt style={{ color: 'var(--rbc-text-tertiary)' }}>{it.label}</dt>
            <dd className="font-mono" style={{ color: 'var(--rbc-text-secondary)' }}>
              {it.value}
            </dd>
          </div>
        ))}
      </dl>
      <p className="text-[11px] leading-relaxed" style={{ color: 'var(--rbc-text-tertiary)' }}>
        本构建没有「关闭玻璃」的用户设置项：透明度由 WPF 宿主的 DWM 亚克力与系统「透明效果」
        控制，动效由系统「减少动画」接管。若要彻底关掉玻璃，请关系统透明效果，而不是在这里加一个假开关。
      </p>
    </div>
  );
}

/**
 * 状态页「一句话运行态」推导 —— 纯函数，无 React 依赖。
 *
 * 为什么单独成文件
 * ----------------
 * 本页是控制台的结论页，读者只记住一行字。这一行字**不能由 JSX 里的
 * 三元表达式现场拼**：那些表达式没有测试面，一旦数据组合变化（例如
 * 「有历史命中计数但当前占用为 0」）就会滑向「加速中」这类没有数据
 * 支撑的措辞。放在这里可以用单测把每种数据组合钉死。
 *
 * 口径纪律（与驱动实现对齐，写文案前逐条核对过源码）
 * ------------------------------------------------
 * 1. `rbctl.c:RbFillStats` 在 `if (!g_Rb.Engine) return;` **之前**只填
 *    Config/几何/延迟类字段；`ReadBytes / ReadHitBytes / CurBytes / WbBytes`
 *    这些引擎计数器在引擎为 NULL 时一律为 0。因此「命中率 > 0」本身就
 *    意味着引擎此刻存在过 —— 但**不代表缓存此刻有占用**。
 * 2. `CurBytes === 0 && WbBytes === 0` ⇒ 本次开机没有任何一个字节被缓存
 *    吸收或回写。此时再拿命中率说事，就是把历史计数器当成当前收益。
 *    本文件把这种组合显式判定为 `zeroBenefit: true`，文案必须说出来。
 * 3. `stats.Enabled` 是 Config.Enabled（rbctl.c），不是「是否已接管卷」。
 *    两者要分开说：总开关关 = 全局旁路；开着但没卷 = 没接管。
 * 4. SafeMode 只把写路径强制直写（rbio.c:RbIsWriteBack 首行），读缓存
 *    仍然有效 —— 文案不能说成「全部旁路」。
 */

import type { RbStats } from '@protocol/types';

export type RunTone = 'ok' | 'warn' | 'danger' | 'neutral';

export interface RunState {
  tone: RunTone;
  /** 页面右上角徽标文案（2-4 字） */
  badge: string;
  /** 首屏唯一结论句 */
  headline: string;
  /** 支撑该结论的事实（只含可核对的数字，不含推测） */
  detail: string;
  /** 本次开机缓存是否确实没有产出（命中计数器不能当作收益） */
  zeroBenefit: boolean;
}

export interface RunInput {
  stats: RbStats;
  /** 已接管（Attached===1）的卷数 */
  mountedVolumes: number;
  /** 驱动枚举到的卷总数；null = 尚未拿到卷列表 */
  totalVolumes: number | null;
}

const MB = 1024 * 1024;

/** 字节命中率（%）；无读流量返回 null —— 与驱动统计口径一致，以字节为准 */
export function hitRateBytes(stats: RbStats): number | null {
  return stats.ReadBytes > 0 ? (stats.ReadHitBytes / stats.ReadBytes) * 100 : null;
}

/** 次数命中率（%）；单列出来是因为它常被误当成收益，需要与字节口径并列展示 */
export function hitRateCount(stats: RbStats): number | null {
  return stats.ReadReq > 0 ? (stats.ReadHit / stats.ReadReq) * 100 : null;
}

const pctText = (v: number | null, digits = 2): string =>
  v === null ? '—（无读流量）' : `${v.toFixed(digits)}%`;

export function deriveRunState({ stats, mountedVolumes, totalVolumes }: RunInput): RunState {
  const curMB = stats.CurBytes / MB;
  const wbMB = stats.WbBytes / MB;
  const dirtyMB = stats.DirtyBytes / MB;
  const servedMB = stats.ReadHitBytes / MB;
  const hitBytes = hitRateBytes(stats);
  const hitCount = hitRateCount(stats);

  /* 数据侧判据：没有任何字节进过缓存，也没有任何字节被回写 */
  const noAbsorption = stats.CurBytes === 0 && stats.WbBytes === 0;
  const vols = totalVolumes === null ? '卷数尚未取到' : `共枚举 ${totalVolumes} 卷`;

  /* ① 熔断优先：异常高于一切 */
  if (stats.PanicActive === 1) {
    return {
      tone: 'danger',
      badge: '全局熔断',
      headline: '全局熔断中：所有 I/O 直通磁盘',
      detail:
        '缓存不再命中，但统计计数器仍照常累计。排除磁盘异常后到「应急」页解除熔断，读写路径会立即恢复。',
      zeroBenefit: true,
    };
  }

  /* ② 安全模式：只影响写路径，不能说成全部旁路 */
  if (stats.SafeMode === 1) {
    return {
      tone: 'warn',
      badge: '安全模式',
      headline: '安全模式生效：写路径强制直写',
      detail:
        '读缓存仍然有效，写不再进缓存（上次非正常退出后的自保护）。确认数据无异常后到「应急」页退出安全模式。',
      zeroBenefit: noAbsorption,
    };
  }

  /* ③ 总开关关闭 = 全局旁路（配置结果，不是故障） */
  if (stats.Enabled === 0) {
    return {
      tone: 'warn',
      badge: '已关闭',
      headline: '缓存总开关已关闭：所有读写直通磁盘',
      detail:
        '收益为 0 是配置结果而不是故障。到「设置 · 常用开关」打开总开关后即时生效，无需重启。',
      zeroBenefit: true,
    };
  }

  /* ④ 开着但没有任何卷被接管 */
  if (mountedVolumes === 0) {
    return {
      tone: 'warn',
      badge: '未接管',
      headline: '没有卷被接管：缓存收益为零',
      detail: `${vols}，当前 0 个卷在加速。到「加速」页对任一数据卷热开启即可开始收集收益，无需重启。`,
      zeroBenefit: true,
    };
  }

  /* ⑤ 已接管但没有读流量：0 不代表失效 */
  if (stats.ReadBytes <= 0) {
    return {
      tone: 'neutral',
      badge: '无读流量',
      headline: `已接管 ${mountedVolumes} 个卷，但还没有读流量`,
      detail: '命中率与延迟分位要等读请求进来才出数；此刻的 0 不等于失效。',
      zeroBenefit: true,
    };
  }

  /* ⑥ 有读流量但没有字节被吸收：命中计数器是历史累计，不是当前收益。
   *    这一条是本机实测会命中的分支（读命中 47.78%，CurBytes/WbBytes 均为 0），
   *    必须显式说明，否则读者会把「命中率 47.8%」当成「正在加速」。 */
  if (noAbsorption) {
    return {
      tone: 'warn',
      badge: '未吸收',
      headline: '已接管卷，但缓存没有吸收任何数据',
      detail:
        `读命中计数器为历史累计（字节 ${pctText(hitBytes)} / 次数 ${pctText(hitCount)}），` +
        `当前占用 ${curMB.toFixed(1)} MB、回写 ${wbMB.toFixed(1)} MB —— 本机此刻没有缓存收益。` +
        '若刚热开启，等读流量进来即可；持续如此请到「诊断」页核对旁路原因。',
      zeroBenefit: true,
    };
  }

  /* ⑦ 正常服务 */
  return {
    tone: 'ok',
    badge: '运行中',
    headline: `缓存正在服务 ${mountedVolumes} 个卷：占用 ${curMB.toFixed(1)} MB，累计省下 ${servedMB.toFixed(1)} MB 磁盘读`,
    detail:
      `字节命中率 ${pctText(hitBytes)}（次数 ${pctText(hitCount)}）；` +
      `回写 ${wbMB.toFixed(1)} MB，脏数据 ${dirtyMB.toFixed(1)} MB。`,
    zeroBenefit: false,
  };
}

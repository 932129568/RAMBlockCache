/**
 * 卷级「为什么没命中」判定 —— 纯函数 + 唯一文案源。
 *
 * 数据从哪来（先把契约说清楚，避免下一个人照错的东西写解析）
 * ------------------------------------------------------
 * 驱动真正的旁路原因码只有一条通道：`RB2_IOCTL_VOLSTATUS`（0x905 /
 * CTL_CODE 0x00222414，见 driver/rb_common2.h:45-60），返回值是
 * `RB2_VOLSTATUS_LIST{ Count, Items[8]{ Letter, State, Reason } }`。
 *
 * 但**桥接没有暴露它**：`bridge/server/index.ts` 只注册了 /rb/rpc 的 RB_MSG
 * 通道与 rbfeatctl 封装好的 flags/l2/excl，`RB2_IOCTL_VOLSTATUS` 没有任何
 * 路由；前端的 `RbVolumeInfo` 里也没有 Reason 字段。也就是说：
 *
 *   「驱动上报的原因码」目前拿不到。
 *
 * 所以本文件做的是**本地推导**：用 GET_VOLUMES（Attached/ReadEnabled/
 * WriteEnabled/IsSystem/Bound）+ GET_CONFIG（Enabled/ReadCacheEnabled/
 * WriteCacheEnabled）+ GET_STATS（PanicActive/SafeMode）按驱动**展示侧**
 * 的判据顺序（driver/rbfeat.c:845-880, RB2_IOCTL_VOLSTATUS）重算一遍，
 * 产出与驱动同一编号空间的 Reason。UI 必须把结果标成「本地推导」，
 * 不能冒充驱动回报值。
 *
 * 编号来源（不是编的，逐条对应源码）
 * --------------------------------
 *   0  可加速（State=1, Reason=0）              rbfeat.c:871-873
 *   1  系统卷默认排除                            rbfeat.c:859
 *   2  用户关闭（!IsAttached）                   rbfeat.c:861
 *   3  熔断/安全模式（RbPanicActive）            rbfeat.c:857
 *   4  引导保护（契约保留；当前 VOLSTATUS 未产生该码）
 *                                               controller Models/RbFeature.cs:83
 *   5  卷已移除（e->Removed）                    rbfeat.c:855
 *   6  流/几何不可用                             rb_common.h:94
 *   7  缓存方向已禁用                            rb_common.h:95
 *   8  最近 IO 超过缓存门                        rb_common.h:96
 *   9  最近进程/准入排除                         rb_common.h:97
 *   10 最近分配/队列资源降级                     rb_common.h:98
 *   11 分页 I/O 直通（CachePagingIo=0）          rb_common.h:99
 *   12 元数据变更窗口（改名/删除/TRIM 期间）      rb_common.h:100
 *
 * 已知判据不一致（必须在 UI 上分开标注，不许假装它不存在）
 * ----------------------------------------------------
 * 展示侧（rbfeat.c:862-868）把「读关 || 写关」整体判成 RB_BYPASS_DIRECTION，
 * 即**只要有一个方向关闭，整卷都报"不可加速"**。
 * 实际 I/O 路径（rbio.c:436-443）是分开判的：READ 只看
 * `Config.ReadCacheEnabled && ext->ReadEnabled`，WRITE 只看
 * `Config.WriteCacheEnabled && ext->WriteEnabled`。
 * 于是「只开读」的卷在驱动展示侧会谎报为完全不可加速，而读其实是能命中的。
 * 本文件对这种情况返回 `mismatch: true` 并把两个方向的真实可用性一起给出，
 * UI 必须同时显示，不能只显示展示侧结论。
 */

import { RB_WRITEMODE, type RbWriteMode } from '@protocol/constants';
import type { RbConfig, RbVolumeInfo } from '@protocol/types';

/** 写模式中文名（唯一事实源；页面与卡片共用，避免两处各写一套） */
export const WRITEMODE_TEXT: Record<number, string> = {
  [RB_WRITEMODE.THROUGH]: '直写',
  [RB_WRITEMODE.BACK]: '回写',
  [RB_WRITEMODE.GLOBAL]: '跟随全局',
};

export const writemodeText = (m: RbWriteMode | number): string => WRITEMODE_TEXT[m] ?? '跟随全局';

/** 需要的最小配置面（GET_CONFIG 的子集；传入 null 表示配置尚未取到） */
export type BypassConfig = Pick<RbConfig, 'Enabled' | 'ReadCacheEnabled' | 'WriteCacheEnabled'>;

export interface VolumeFactsInput {
  volume: RbVolumeInfo;
  /** null = 配置尚未拉到，无法判断全局开关 */
  cfg: BypassConfig | null;
  panic: boolean;
  safeMode: boolean;
}

export interface VolumeVerdict {
  /** 与驱动 Reason 同一编号空间；-1 = 配置尚未取到，暂不判定 */
  code: number;
  /** 短名（徽标用） */
  name: string;
  /** 中文直译（说清"为什么"） */
  text: string;
  /** 解除该旁路的动作（null = 无需动作） */
  action: string | null;
  /** 读方向在当前配置下是否真能命中（rbio.c 实际判据） */
  readUsable: boolean;
  /** 写方向在当前配置下是否真能进缓存（rbio.c 实际判据） */
  writeUsable: boolean;
  /** 展示侧结论与实际判据不一致（只开一个方向时出现） */
  mismatch: boolean;
  /** 判定来源：本地推导（桥接未暴露 VOLSTATUS） */
  basis: 'derived' | 'pending';
}

/** 原因码 → 文案（唯一事实源；页面不得另写一套字符串） */
export const BYPASS_TEXT: Record<number, { name: string; text: string }> = {
  0: { name: '可加速', text: '判据满足可进入缓存。最近一次请求级旁路原因（8-12）未由桥接导出，不能保证此刻每笔 I/O 都在缓存里。' },
  1: { name: '系统卷', text: '系统卷默认不进缓存（驱动展示侧把系统卷判为排除项）；可手动热开启，风险自负。' },
  2: { name: '用户关闭', text: '热开关关闭：本卷读写直接到磁盘，缓存里该卷内容已丢弃。' },
  3: { name: '熔断/安全', text: '全局熔断或安全模式生效：I/O 直通磁盘。' },
  4: { name: '引导保护', text: '引导关键卷保护（契约保留码；当前驱动 VOLSTATUS 未产生该码）。' },
  5: { name: '已移除', text: '卷设备正在移除或已移除。' },
  6: { name: '未绑定/几何', text: '过滤驱动尚未绑定该卷栈，或缓存流几何不可用。' },
  7: { name: '方向关闭', text: '缓存方向开关关闭（展示侧判据：读或写任一方向关闭即整卷不可加速）。' },
  8: { name: 'IO 超门', text: '最近一次 I/O 超过 MaxCacheIoKB 门限，被直通。' },
  9: { name: '准入排除', text: '最近一次请求被进程/路径准入名单拒绝。' },
  10: { name: '资源降级', text: '最近一次分配失败或队列资源不足，退化为直通。' },
  11: { name: '分页 I/O', text: '分页 I/O（映射节读写）不进缓存：CachePagingIo=0 的既定行为。' },
  12: { name: '元数据窗', text: '处于改名/删除/截断/TRIM 的变更窗口，期间读写一律直通。' },
};

/**
 * 按展示侧判据顺序推导（rbfeat.c RB2_IOCTL_VOLSTATUS 的 if/else 链）。
 * 注意：5（已移除）与 8/9/10/11/12（请求级）在本地推不出来 —— 它们需要
 * 驱动内部状态，不在 GET_VOLUMES 里。本函数不会伪造这些码。
 */
export function deriveVolumeVerdict({ volume: v, cfg, panic, safeMode }: VolumeFactsInput): VolumeVerdict {
  const globalEnabled = cfg ? cfg.Enabled === 1 : true;
  const globalRead = cfg ? cfg.ReadCacheEnabled === 1 : true;
  const globalWrite = cfg ? cfg.WriteCacheEnabled === 1 : true;

  /* 实际 I/O 路径的两条判据（rbio.c:436-443），与展示侧分开计算 */
  const attachedAndBound = v.Attached === 1 && v.Bound === 1;
  const readUsable = attachedAndBound && globalEnabled && globalRead && v.ReadEnabled === 1 && !panic;
  const writeUsable = attachedAndBound && globalEnabled && globalWrite && v.WriteEnabled === 1 && !panic;

  const base = { readUsable, writeUsable, mismatch: false, basis: 'derived' as const };

  if (cfg === null) {
    return {
      ...base,
      code: -1,
      name: '待判定',
      text: '配置尚未取到，暂时无法判断全局开关是否关闭；下面的方向开关仍可直接操作。',
      action: null,
      basis: 'pending',
    };
  }

  if (panic) {
    return {
      ...base,
      code: 3,
      name: BYPASS_TEXT[3]!.name,
      text: BYPASS_TEXT[3]!.text,
      action: '到「应急」页解除熔断。',
    };
  }

  if (safeMode) {
    return {
      ...base,
      code: 3,
      name: '安全模式',
      text: '安全模式：写路径强制直写（rbio.c:RbIsWriteBack 首行），读缓存仍可命中。',
      action: '确认数据无异常后到「应急」页退出安全模式。',
    };
  }

  if (v.IsSystem === 1) {
    return {
      ...base,
      code: 1,
      name: BYPASS_TEXT[1]!.name,
      text: BYPASS_TEXT[1]!.text,
      action: '需要时点「热开启」手动接管（开机自动挂载仍会跳过系统卷）。',
    };
  }

  if (v.Attached === 0) {
    return {
      ...base,
      code: 2,
      name: BYPASS_TEXT[2]!.name,
      text: BYPASS_TEXT[2]!.text,
      action: '点「热开启」接管本卷，无需重启。',
    };
  }

  if (v.Bound === 0) {
    return {
      ...base,
      code: 6,
      name: BYPASS_TEXT[6]!.name,
      text: '过滤驱动未绑定该卷栈（Bound=0）。驱动未导出 GeometryValid，无法进一步区分"流不可用"与"几何不可用"。',
      action: '确认驱动已加载且该卷不是动态卷/存储空间；必要时重新挂载。',
    };
  }

  if (!globalEnabled) {
    return {
      ...base,
      code: 7,
      name: '总开关关闭',
      text: '缓存总开关（Config.Enabled）关闭：所有卷都直通磁盘，与单个卷的开关无关。',
      action: '到「设置 · 常用开关」打开总开关。',
    };
  }

  const displaySaysBypass = globalRead === false || v.ReadEnabled === 0 || globalWrite === false || v.WriteEnabled === 0;
  if (displaySaysBypass) {
    /* 展示侧：任一方向关闭 ⇒ 整卷 RB_BYPASS_DIRECTION。
     * 实际侧：另一个方向仍可能命中 —— 这就是 mismatch 的判定条件。 */
    const mismatch = readUsable !== writeUsable;
    const usableSide = readUsable ? '读' : writeUsable ? '写' : null;
    return {
      ...base,
      code: 7,
      name: BYPASS_TEXT[7]!.name,
      text: usableSide
        ? `展示判据判整卷不可加速（读 ${v.ReadEnabled === 1 ? '开' : '关'} / 写 ${v.WriteEnabled === 1 ? '开' : '关'}）；` +
          `但实际 I/O 路径只关闭了单方向，${usableSide}方向仍可命中。`
        : '读、写两个方向都关闭：本卷完全直通。',
      action: usableSide
        ? `若只想保留${usableSide}缓存，可以不动；要让整卷都进缓存，把另一方向也打开。`
        : '打开至少一个方向，或直接热停用本卷。',
      mismatch,
    };
  }

  return {
    ...base,
    code: 0,
    name: BYPASS_TEXT[0]!.name,
    text: BYPASS_TEXT[0]!.text,
    action: null,
  };
}

/* ============================ L2 归属 ============================ */

export interface L2Config {
  /** 容器所在卷盘符；null = 未配置（驱动侧 letter=0 打印成 '-'） */
  letter: string | null;
  sizeGB: number;
  enabled: boolean;
}

/**
 * 解析 `rbfeatctl l2 status` 的第一行。
 *
 * 格式固定来自 src/ctl/rbfeatctl.c:309-311：
 *   `L2 config: letter=%lc sizeGB=%lu flagsL2=%s`
 * 桥接 /rb/rbfeat 把整段文本塞进 `l2` 字段（bridge/server/index.ts:398-408），
 * **没有结构化字段**。所以这里做保守解析：匹配不上就返回 null，
 * 由 UI 显示「未提供」，绝不猜一个盘符出来。
 */
export function parseL2Config(raw: string): L2Config | null {
  const m = /L2 config: letter=([A-Za-z-]) sizeGB=(\d+) flagsL2=(on|off)/.exec(raw);
  if (!m) return null;
  const letter = m[1] === '-' ? null : (m[1] ?? '').toUpperCase();
  const gb = Number(m[2]);
  if (!Number.isFinite(gb)) return null;
  return { letter, sizeGB: gb, enabled: m[3] === 'on' };
}

/** 单卡的 L2 归属文案（与 parseL2Config 同源，避免页面各自写判断） */
export function l2OwnerText(l2: L2Config | null, letter: string): { badge: string; tone: 'ok' | 'neutral' | 'info' } {
  if (!l2) return { badge: 'L2 归属未提供', tone: 'neutral' };
  if (!l2.enabled) return { badge: 'L2 关闭', tone: 'neutral' };
  if (l2.letter === letter) return { badge: `L2 容器所在卷（${l2.sizeGB} GB）`, tone: 'ok' };
  return { badge: `非 L2 卷（容器在 ${l2.letter ?? '?'}:）`, tone: 'info' };
}

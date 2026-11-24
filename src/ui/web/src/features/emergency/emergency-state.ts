/**
 * 应急页的状态判定 —— 纯函数，唯一目的是**不把「没取到」读成「正常」**。
 *
 * 判据来源与其它页完全一致：`RbStats.PanicActive` / `RbStats.SafeMode`
 * （同一份统计、同一个 transport）。本页**不新增第三套旁路口径**：
 * `rbfeat.c:862-868`（展示侧按方向整卷判）与 `rbio.c:436-443`（读路径读写分判）
 * 的不一致是已登记的 M-2，不在这里重判、也不在这里"修正"。
 *
 * 为什么推荐动作只做**标记**而不重排按钮：
 * 这是救援页。按钮位置随状态漂移 = 光标下那一格会换人，误触代价远大于
 * "顺手"带来的便利。所以顺序恒定，只用 `recommended` 打一个提示。
 */

import type { RbStats } from '@protocol/types';

export type EmergencyTone = 'ok' | 'warn' | 'danger' | 'neutral';

export type EmergencyActionKey = 'panic' | 'panicClear' | 'flush' | 'exitSafeMode';

export interface EmergencyState {
  tone: EmergencyTone;
  /** 标题行徽标文案（与 tone 同源，避免两处判断漂移） */
  badge: string;
  headline: string;
  detail: string;
  /** 统计缺失：界面必须显式说「未知」，不得渲染成「正常运行」 */
  unknown: boolean;
  /** 建议的下一步；只高亮不重排（见文件头注释） */
  recommended: EmergencyActionKey | null;
}

export function deriveEmergencyState(stats: RbStats | undefined): EmergencyState {
  if (!stats) {
    return {
      tone: 'neutral',
      badge: '状态未知',
      headline: '尚未取到统计快照 —— 当前是否熔断、是否处于安全模式都无从判断。',
      detail:
        '本页不会把「没取到」显示成「正常」。先到「状态」页确认控制通道是否连通；' +
        '若那边正常而这里仍为空，说明本页还没完成首次轮询。下面的救援按钮仍然可用，但此刻点击属于盲操作。',
      unknown: true,
      recommended: null,
    };
  }

  const panicking = stats.PanicActive === 1;
  const safeMode = stats.SafeMode === 1;

  if (panicking && safeMode) {
    return {
      tone: 'danger',
      badge: '熔断 + 安全模式',
      headline: '全局熔断与安全模式同时生效：I/O 已经全部直通磁盘，且写路径强制直写。',
      detail:
        '两者互不替代 —— 熔断管的是缓存命中，安全模式管的是写模式。' +
        '解除熔断会等待在飞 I/O 的自愈世代追平，超时则拒绝恢复（fail-closed）。',
      unknown: false,
      recommended: 'panicClear',
    };
  }

  if (panicking) {
    return {
      tone: 'warn',
      badge: '熔断中',
      headline: '全局熔断中：所有 I/O 已直通磁盘，缓存不再命中。',
      detail:
        '熔断期间缓存统计仍在累计但不会命中。解除前请先确认磁盘健康；' +
        '解除动作会等待自愈世代追平，超时则拒绝恢复（fail-closed，安全方向）。',
      unknown: false,
      recommended: 'panicClear',
    };
  }

  if (safeMode) {
    return {
      tone: 'danger',
      badge: '安全模式',
      headline: '安全模式生效中：强制全局直写（放弃回写收益，换取断电零丢失）。',
      detail: '退出后恢复原本的写模式。驱动按当前状态响应：不在安全模式时点击无副作用。',
      unknown: false,
      recommended: 'exitSafeMode',
    };
  }

  return {
    tone: 'ok',
    badge: '未熔断 / 未进安全模式',
    headline: '驱动当前既未熔断、也不在安全模式 —— 下面四个动作此刻都是「预防性」的。',
    detail:
      '本页只回答救援动作的当前态；缓存是否真的接管、命中多少，以「状态」页为准' +
      '（同一份统计，不另设判据）。写模式下没有脏数据时，「立即刷写」会秒回。',
    unknown: false,
    recommended: null,
  };
}

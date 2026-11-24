/**
 * 收益页的取数与措辞 —— 纯函数，和渲染完全分离。
 *
 * 这一页只有一件事要守住：**「没有收益」和「没取到数据」是两句不同的话**。
 * 前者是真实的 0，后者是未知。旧实现把两者都渲染成 `0.0 MB / —`，
 * 读者无法分辨"缓存没用"还是"根本没连上"。
 *
 * 口径（与驱动统计一致，不另立一套）：
 *   · 字节命中率 = ReadHitBytes / ReadBytes，按**字节**，不是按次数；
 *   · 收益 = 命中免下盘的字节省下的磁盘读，不是"加速倍数"。
 */

import type { RbStats } from '@protocol/types';

export type BenefitTone = 'ok' | 'warn' | 'neutral';

export interface BenefitVerdict {
  tone: BenefitTone;
  badge: string;
  headline: string;
  detail: string;
}

export function fmtMB(bytes: number): string {
  return (bytes / 1024 / 1024).toFixed(1);
}

export function fmtTime(t: number): string {
  return new Date(t).toLocaleTimeString('zh-CN', { hour12: false });
}

/** 字节命中率（%）。ReadBytes<=0 时返回 null —— 0 分母不是 0% 命中。 */
export function hitRatePct(stats: RbStats | undefined): number | null {
  if (!stats || stats.ReadBytes <= 0) return null;
  return (stats.ReadHitBytes / stats.ReadBytes) * 100;
}

export function deriveBenefitVerdict(stats: RbStats | undefined): BenefitVerdict {
  if (!stats) {
    return {
      tone: 'neutral',
      badge: '尚未取到统计',
      headline: '尚未取到统计快照 —— 这里的空白是「还不知道」，不是「收益为 0」。',
      detail: '驱动可能未加载、桥接不通，或本页还没完成首次轮询。先到「状态」页确认控制通道是否连通。',
    };
  }

  if (stats.ReadBytes <= 0) {
    return {
      tone: 'neutral',
      badge: '尚无读流量',
      headline: '本次开机还没有读 I/O —— 没有可计算的命中率。',
      detail: '曲线与热力会在挂载卷并产生读 I/O 后开始填充；空窗口不画 0 曲线冒充收益。',
    };
  }

  if (stats.ReadHit === 0) {
    return {
      tone: 'warn',
      badge: '零命中',
      headline: `本次开机已读 ${fmtMB(stats.ReadBytes)} MB，但一笔读都没有命中 —— 缓存没有替你省下任何字节。`,
      detail:
        '这通常意味着卷还没接管、缓存还没预热，或当前走在旁路/直写路径上。' +
        '命中率 0% 本身不是故障，但它也不是收益：先到「卷」页确认读写开关与旁路原因。',
    };
  }

  return {
    tone: 'ok',
    badge: '有真实收益',
    headline: `本次开机已读 ${fmtMB(stats.ReadBytes)} MB，其中 ${fmtMB(stats.ReadHitBytes)} MB 直接来自内存。`,
    detail: `相当于替这块盘省掉 ${stats.ReadHit.toLocaleString('zh-CN')} 次读寻道（按字节省下的磁盘读计，不是按次数）。`,
  };
}

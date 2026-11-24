/**
 * 设置页的静态契约（白名单 + 锚点目录）。
 * 单独成文件是因为它同时被「页面校验」与「分组组件」消费：
 *   - BLOCK_SIZES：UI 五档白名单，保存前还要再校验一次（红线 R6，131072 永久禁用）；
 *   - TOC：左锚点目录，id 必须与 5 个 SectionCard 的 id 一一对应。
 */

/** 合法缓存块大小（驱动 rbctl.c rb_legal_bs[] / rbrebuild.c 五档白名单同款） */
export const BLOCK_SIZES: readonly number[] = [4096, 8192, 16384, 32768, 65536];

/** 左锚点目录：与 5 张分组卡一一对应（id 必须同步） */
export const TOC = [
  { id: 'sec-common', label: '常用开关与场景' },
  { id: 'sec-memory', label: '内存预算与块几何' },
  { id: 'sec-writeback', label: '回写与预取' },
  { id: 'sec-features', label: 'L2 与排除名单' },
  { id: 'sec-boot', label: '开机策略与外观' },
] as const;

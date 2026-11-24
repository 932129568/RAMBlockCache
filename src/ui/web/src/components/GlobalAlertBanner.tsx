import { Link } from 'react-router';
import { useQuery } from '@tanstack/react-query';
import { AnimatePresence, motion } from 'motion/react';
import { useDriverStore } from '@state/driver-store';
import { DUR, EASE, useMotion } from '@lib/motion';
import { Icons } from './ui';

/**
 * [U2 2026-11-06] 全局异常面（status-first）：熔断/安全模式/丢脏/引导失败计数
 * 非零时在任意页面顶部置顶显示——操作型仪表盘纪律：异常优先于一切常规内容。
 * 复用 StatsPoller 的 ['rb','stats'] 查询（React Query 同键去重，零额外轮询）。
 * 仅在异常态渲染；正常态零 DOM、零开销。
 */
export default function GlobalAlertBanner() {
  const transport = useDriverStore((s) => s.transport);
  const { reduce } = useMotion();
  const { data: stats } = useQuery({
    queryKey: ['rb', 'stats'],
    queryFn: async () => {
      const result = await transport.getStats();
      if (!result.ok) throw new Error(result.error.message);
      return result.value;
    },
    retry: 0,
  });
  if (!stats) return null;

  const alerts: { tone: 'danger' | 'warning'; text: string; to: string; link: string }[] = [];
  if (stats.PanicActive === 1)
    alerts.push({ tone: 'danger', text: '熔断透传中：一切 I/O 直写盘，缓存未生效', to: '/emergency', link: '应急页' });
  if (stats.SafeMode === 1)
    alerts.push({ tone: 'warning', text: '安全模式（上次异常退出）：所有卷强制直写', to: '/emergency', link: '应急页' });
  if (stats.LostDirtyBytes > 0)
    alerts.push({
      tone: 'danger',
      text: `检测到丢失脏数据 ${stats.LostDirtyBytes} 字节——建议诊断页排查`,
      to: '/diagnostics',
      link: '诊断页',
    });
  if ((stats.BootFails ?? 0) > 0)
    alerts.push({ tone: 'warning', text: `引导失败计数 ${stats.BootFails}（boot_guard 记录）`, to: '/emergency', link: '应急页' });
  if (alerts.length === 0) return null;

  return (
    <div role="alert" className="mx-auto mt-2 max-w-6xl px-4" style={{ width: '100%' }}>
      {/* [A7 2026-11-11] 告警条是"异常优先于一切"的置顶面，但从异常恢复到正常时
          它是瞬间消失的（React 直接卸载）——用户来不及确认"告警已解除"，容易怀疑
          是不是没修好。改为 AnimatePresence 出场：滑动 + 收起高度，明确传达"已解除"。
          入场用 stagger，多条同时出现时依次落下，不糊成一团。

          [Tier 1 2026-11-21] 挂 `.rbc-tier-1`（悬浮指挥玻璃：bezel 20px / blur 2px /
          thickness 28px）。它是置顶面，属于"悬浮指挥层"，与页面内 Tier 2 叙事玻璃
          分层不同。三处刻意保留现状，且**明写清楚哪部分真的生效**：
            · 生效：bezel 圆角 20px、thickness 内壁反光、外投影 —— 这三项是
              `.rbc-tier-1` 的主视觉，不受内联样式影响；
            · **不生效**：`backdrop-filter: blur(2px)`。本条的内联 `background`
              是**不透明的语义底色**（danger/warning），它会盖住 Tier 1 的浅色渐变，
              模糊层没有可透射的内容，等于 inert。这是有意的取舍——告警的语义色
              不能为了让"玻璃看起来像玻璃"而丢掉。不要因为看不到模糊就去掉这个类：
              去掉后圆角与厚度也没了；
            · 原来那条 `rounded-[var(--rbc-radius-md)]` 已移除，圆角交给 Tier 1 的
              bezel 统一给，避免两个圆角规则抢同一条声明。
          条内只有文字与链接，没有嵌套卡片，因此不触发"Tier 1 内禁止次级玻璃"。 */}
      <AnimatePresence initial={false}>
        {alerts.map((a, i) => {
          const fg = a.tone === 'danger' ? 'var(--rbc-danger-fg)' : 'var(--rbc-warning-fg)';
          const bg = a.tone === 'danger' ? 'var(--rbc-danger-bg)' : 'var(--rbc-warning-bg)';
          const bd = a.tone === 'danger' ? 'var(--rbc-danger-border)' : 'var(--rbc-warning-border)';
          return (
            <motion.div
              key={a.text}
              data-testid="global-alert-row"
              layout={!reduce}
              initial={reduce ? false : { opacity: 0, y: -8, height: 0 }}
              animate={{ opacity: 1, y: 0, height: 'auto' }}
              exit={reduce ? { opacity: 0 } : { opacity: 0, y: -8, height: 0 }}
              transition={{
                duration: reduce ? 0 : DUR.base,
                ease: EASE.decel,
                delay: reduce ? 0 : i * 0.05,
              }}
              className="rbc-tier-1 mb-1 flex items-center gap-2 overflow-hidden px-3 py-1.5 text-xs"
              style={{ color: fg, background: bg, border: `1px solid ${bd}` }}
            >
              <Icons.shield size={14} />
              <span className="font-medium">{a.text}</span>
              <span className="flex-1" />
              <Link to={a.to} className="underline underline-offset-2" style={{ color: fg }}>
                {a.link} →
              </Link>
            </motion.div>
          );
        })}
      </AnimatePresence>
    </div>
  );
}

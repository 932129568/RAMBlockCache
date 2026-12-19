import { useEffect, useRef, useState, type ReactNode } from 'react';
import { useQueryClient } from '@tanstack/react-query';
import { NavLink, Outlet, useLocation, useNavigate } from 'react-router';
import { ErrorBoundary } from 'react-error-boundary';
import { useHotkeys } from 'react-hotkeys-hook';
import { Button } from '@components/ui/controls';
import { Icons } from '@components/ui/icons';
import { useDriverStore } from '@state/driver-store';
import ConsoleFrame from './ConsoleFrame';
import renderPageError from './ConsoleError';
import LegacySession, { type LegacySessionState } from './LegacySession';
import { preloadLegacyPage, preloadOtherLegacyPages } from './legacy-pages';
import { lazyOverlay } from './lazy-overlay';

const CommandPalette = lazyOverlay(() => import('./CommandPalette'));

const NAV = [
  { to: '/status', label: '状态', icon: Icons.gauge },
  { to: '/volumes', label: '加速', icon: Icons.disk },
  { to: '/benefit', label: '收益', icon: Icons.trend },
  { to: '/diagnostics', label: '诊断', icon: Icons.pulse },
  { to: '/emergency', label: '应急', icon: Icons.shield },
  { to: '/settings', label: '设置', icon: Icons.sliders },
] as const;

export default function App() {
  const { pathname } = useLocation();
  useEffect(() => { preloadLegacyPage(pathname); }, [pathname]);
  useEffect(() => {
    // [FIX 2026-12-15] 首屏就绪后利用空闲时间预热其余页面分块，键盘/命令面板首次切换同样无回退帧。
    const run = () => { preloadOtherLegacyPages(pathname); };
    if (typeof requestIdleCallback === 'function') {
      const id = requestIdleCallback(run, { timeout: 1500 });
      return () => cancelIdleCallback(id);
    }
    const id = window.setTimeout(run, 250);
    return () => window.clearTimeout(id);
  }, [pathname]);
  return (
    <LegacySession>
      {(session, surfaces) => <LegacyFrame session={session} surfaces={surfaces} />}
    </LegacySession>
  );
}

function LegacyFrame({ session, surfaces }: { session: LegacySessionState; surfaces: ReactNode }) {
  const { phase, version, lastError, connect } = session;
  const { pathname } = useLocation();
  const navigate = useNavigate();
  const queryClient = useQueryClient();
  const [cmdOpen, setCmdOpen] = useState<boolean | null>(null);
  const commandTrigger = useRef<HTMLButtonElement>(null);
  const refresh = async () => {
    await connect();
    if (useDriverStore.getState().phase === 'online') {
      await queryClient.invalidateQueries({ queryKey: ['rb'] });
    }
  };
  useHotkeys('ctrl+k,meta+k', () => setCmdOpen((v) => !v), { preventDefault: true });

  // Alt+1..6 直达页面（react-hotkeys-hook，P1-5 键盘导航）
  const navCombos = NAV.map((_, i) => `alt+${i + 1}`).join(',');
  useHotkeys(
    navCombos,
    (_e, h) => {
      const keyNum = Number(h.keys?.[0]);
      const idx = Number.isFinite(keyNum) ? keyNum - 1 : -1;
      const target = idx >= 0 ? NAV[idx] : undefined;
      if (target) navigate(target.to);
    },
    { preventDefault: true },
  );


  return (
    <ConsoleFrame
      refresh={refresh}
      beforeHeader={surfaces}
      versionLabel={version ? `v${version.Major}.${version.Minor} Build${version.Build}` : '未握手'}
      connectionTitle={lastError ? `最近错误：${lastError.message}` : undefined}
      connectionTone={phase === 'online' ? 'success' : phase === 'degraded' ? 'warning' : 'danger'}
      connectionLabel={<>
        {phaseLabel(phase)}
        {version && <span className="hidden font-mono md:inline">· 协议 v{version.ProtocolVersion}</span>}
      </>}
      navigation={
        <nav
          className="rbc-console-nav"
          aria-label="主导航"
          data-no-drag
        >
          {NAV.map(({ to, label, icon: Icon }, i) => (
            <NavLink
              key={to}
              to={to}
              title={`${label}（Alt+${i + 1}）`}
              /* [FIX 2026-12-15] 悬停/聚焦即预取页面模块，点击时直接命中已装载缓存，
               * 首次进入不再出现 PageFallback 帧。 */
              onPointerEnter={() => { preloadLegacyPage(to); }}
              onFocus={() => { preloadLegacyPage(to); }}
              /* [UI-2026-11-12] 原为 !rounded-[--rbc-radius-pill]：999px 胶囊
               * 是 SaaS 后台语汇。本控制台的定调是工业仪器盘（窄圆角 + 发丝边），
               * 所以改成 4px 方角；快捷键在 title 里可发现（此前 Alt+1..6 只能靠读源码）。 */
              className="rbc-nav-item relative !rounded-[var(--rbc-radius-sm)] !px-3 !py-1.5"
            >
              <Icon size={15} />
              <span>{label}</span>
            </NavLink>
          ))}
        </nav>
      }
      actions={
        <button ref={commandTrigger} type="button" className="rbc-btn rbc-btn-ghost"
          aria-label="打开快捷命令面板 (Ctrl+K)" aria-haspopup="dialog" aria-expanded={cmdOpen === true}
          onClick={() => setCmdOpen(true)}
        >
          Ctrl+K
        </button>
      }
      renderOverlay={
        ({ glassPreset, cycleGlassPreset, compactMode, setCompactMode, accentTheme, setAccentTheme }, hosted) => cmdOpen !== null && (
          <ErrorBoundary fallbackRender={renderPageError}>
            <CommandPalette open={cmdOpen} onOpenChange={setCmdOpen}
              restoreFocus={() => commandTrigger.current?.focus({ preventScroll: true })}
            >
              <div className="grid grid-cols-3 gap-1.5">
                {NAV.map((item, i) => (
                  <Button
                    key={item.to}
                    tone="secondary"
                    onClick={() => {
                      navigate(item.to);
                      setCmdOpen(false);
                    }}
                  >
                    {i + 1}. {item.label}
                  </Button>
                ))}
              </div>
              <div className="flex flex-wrap gap-1.5 pt-1" style={{ borderTop: '1px solid var(--rbc-border)' }}>
                {hosted && (
                  <Button tone="secondary" onClick={cycleGlassPreset}>
                    切换玻璃 ({glassPreset === 'clear' ? '通透' : glassPreset === 'privacy' ? '护眼' : '均衡'})
                  </Button>
                )}
                <Button tone="secondary" onClick={() => setCompactMode((v) => !v)}>
                  布局: {compactMode ? '紧凑' : '舒适'}
                </Button>
                <Button
                  tone="secondary"
                  onClick={() => {
                    const next = accentTheme === 'amber' ? 'azure' : accentTheme === 'azure' ? 'emerald' : 'amber';
                    setAccentTheme(next);
                  }}
                >
                  主题色: {accentTheme === 'amber' ? '琥珀' : accentTheme === 'azure' ? '海蓝' : '翡翠'}
                </Button>
                <Button
                  tone="primary"
                  onClick={() => {
                    refresh();
                    setCmdOpen(false);
                  }}
                >
                  立即刷新 (F5)
                </Button>
              </div>
            </CommandPalette>
          </ErrorBoundary>
        )
      }
    >
      <ErrorBoundary fallbackRender={renderPageError} resetKeys={[pathname]}>
        <div key={pathname} className="rbc-legacy-enter">
          <Outlet />
        </div>
      </ErrorBoundary>
    </ConsoleFrame>
  );
}

function phaseLabel(phase: string): string {
  switch (phase) {
    case 'online':
      return '已连接';
    case 'connecting':
      return '握手中';
    case 'degraded':
      return '降级运行';
    case 'offline':
      return '未连接';
    default:
      return '待握手';
  }
}

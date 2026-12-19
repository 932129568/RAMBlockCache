import { useRef, type ReactNode } from 'react';
import { useHotkeys } from 'react-hotkeys-hook';
import { Badge, Button } from '@components/ui/controls';
import { BrandMark } from '@components/ui/brand';
import { useLiquidGlassPointer } from '../hooks/useLiquidGlassPointer';
import { useNativeGlassSync } from '../hooks/useNativeGlassSync';
import { useWindowChrome } from '../hooks/useWindowChrome';
import { useConsoleAppearance } from '../hooks/useConsoleAppearance';
import './console-frame.css';

type ConsoleFrameProps = {
  children: ReactNode;
  contentId?: string;
  refresh: () => void;
  versionLabel?: string;
  connectionLabel: ReactNode;
  connectionTitle?: string | undefined;
  connectionTone?: 'success' | 'warning' | 'danger' | 'neutral';
  navigation?: ReactNode;
  actions?: ReactNode;
  beforeHeader?: ReactNode;
  renderOverlay?: (appearance: ReturnType<typeof useConsoleAppearance>, hosted: boolean) => ReactNode;
};

export default function ConsoleFrame({
  children, contentId = 'console-content', refresh, versionLabel = '未握手', connectionLabel, connectionTitle,
  connectionTone = 'neutral', navigation, actions, beforeHeader, renderOverlay,
}: ConsoleFrameProps) {
  const rootRef = useRef<HTMLDivElement>(null);
  useLiquidGlassPointer(rootRef);
  useNativeGlassSync('[data-rbc-glass], [data-rbc-native-glass], .rbc-tier-1, .rbc-tier-2, .rbc-card');
  const win = useWindowChrome();
  const appearance = useConsoleAppearance();
  const { glassPreset, cycleGlassPreset } = appearance;
  useHotkeys('f5', refresh, { preventDefault: true });

  return (
    <div
      ref={rootRef}
      data-rbc-glass="regular"
      data-rbc-glass-id="app-shell"
      className="rbc-app-bg rbc-console"
    >
      <div className="rbc-desktop-bleed-canvas" aria-hidden="true" />
      <a className="rbc-console-skip" href={`#${contentId}`} onClick={(event) => {
        event.preventDefault();
        document.getElementById(contentId)?.focus();
      }}>跳到主要内容</a>
      {beforeHeader}
      <header
        data-rbc-glass="lip"
        data-rbc-glass-id="topbar"
        className="rbc-glass rbc-console-header"
        onPointerDown={
          win.hosted
            ? (e) => {
                // 只响应左键，且只在顶栏空白/非交互区域起拖。
                if (e.button !== 0) return;
                if ((e.target as HTMLElement).closest('[data-no-drag]')) return;
                win.beginDrag();
              }
            : undefined
        }
        onDoubleClick={
          win.hosted
            ? (e) => {
                if ((e.target as HTMLElement).closest('[data-no-drag]')) return;
                win.toggleMaximize();
              }
            : undefined
        }
      >
        <div className={win.hosted ? 'rbc-console-bar rbc-console-bar-hosted' : 'rbc-console-bar'}>
          <div className="rbc-console-brand" data-no-drag>
            <BrandMark size={22} />
            <span className="rbc-console-product">RAMBlockCache</span>
            <span className="rbc-console-version"><Badge tone="neutral">{versionLabel}</Badge></span>
          </div>
          <div className="rbc-console-actions" data-no-drag>
            <Button tone="ghost" ariaLabel="立即刷新状态与统计" onClick={refresh}>刷新</Button>
            {actions}
            {win.hosted && (
              <Button
                tone="ghost"
                ariaLabel="切换毛玻璃透光度（通透 / 均衡 / 护眼）"
                onClick={cycleGlassPreset}
              >
                {glassPreset === 'clear' ? '玻璃:通透' : glassPreset === 'privacy' ? '玻璃:护眼' : '玻璃:均衡'}
              </Button>
            )}
          </div>
          <div
            data-no-drag
            title={connectionTitle}
            className="rbc-liquid-pill rbc-console-connection"
            style={connectionTone === 'neutral' ? undefined : {
              background: `var(--rbc-${connectionTone}-bg)`,
              border: `1px solid var(--rbc-${connectionTone}-border)`,
              color: `var(--rbc-${connectionTone}-fg)`,
            }}
          >
            <span
              aria-hidden
              className={connectionTone === 'success' ? 'rbc-pulse-dot' : ''}
              style={{ width: 7, height: 7, borderRadius: '50%', background: 'currentColor' }}
            />
            <span>{connectionLabel}</span>
          </div>
          {/* [284] 窗口三键：仅宿主内渲染。
              浏览器直开时画三个点了没用的按钮比不画更糟，所以整体条件渲染。
              造型对齐 Windows 11：最小化/最大化 40x32、关闭 40x32 悬停转红。 */}
          {win.hosted && (
            <div className="rbc-console-caption" data-no-drag>
              <button
                type="button"
                aria-label="最小化"
                title="最小化"
                className="rbc-win-btn"
                onClick={(e) => {
                  e.stopPropagation();
                  win.minimize();
                }}
              >
                <svg width="10" height="10" viewBox="0 0 10 10" aria-hidden>
                  <path d="M1 5h8" stroke="currentColor" strokeWidth="1" strokeLinecap="round" />
                </svg>
              </button>
              <button
                type="button"
                aria-label={win.maximized ? '还原' : '最大化'}
                title={win.maximized ? '还原' : '最大化'}
                className="rbc-win-btn"
                onClick={(e) => {
                  e.stopPropagation();
                  win.toggleMaximize();
                }}
              >
                {win.maximized ? (
                  <svg width="10" height="10" viewBox="0 0 10 10" aria-hidden>
                    <rect x="1" y="3" width="6" height="6" fill="none" stroke="currentColor" strokeWidth="1" />
                    <path d="M3 3V1h6v6H7" fill="none" stroke="currentColor" strokeWidth="1" />
                  </svg>
                ) : (
                  <svg width="10" height="10" viewBox="0 0 10 10" aria-hidden>
                    <rect x="1.5" y="1.5" width="7" height="7" fill="none" stroke="currentColor" strokeWidth="1" />
                  </svg>
                )}
              </button>
              <button
                type="button"
                aria-label="关闭"
                title="关闭"
                className="rbc-win-btn rbc-win-btn-close"
                onClick={(e) => {
                  e.stopPropagation();
                  win.close();
                }}
              >
                <svg width="10" height="10" viewBox="0 0 10 10" aria-hidden>
                  <path d="M1.5 1.5l7 7M8.5 1.5l-7 7" stroke="currentColor" strokeWidth="1" strokeLinecap="round" />
                </svg>
              </button>
            </div>
          )}
        </div>
      </header>
      <div className={navigation ? 'rbc-console-workspace rbc-console-workspace-nav' : 'rbc-console-workspace'}>
        {navigation}
        <main className="rbc-console-main" id={contentId} tabIndex={-1}>
          <div className="rbc-console-content">{children}</div>
        </main>
      </div>
      {renderOverlay?.(appearance, win.hosted)}
    </div>
  );
}

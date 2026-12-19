import { Activity, useEffect, useState } from 'react';
import { useQueryClient } from '@tanstack/react-query';
import { ErrorBoundary } from 'react-error-boundary';
import V12Status from '@features/status/V12Status';
import { useV12Status, v12StatusQueryKey } from '../bridge/v12-status';
import ConsoleFrame from './ConsoleFrame';
import renderPageError from './ConsoleError';
import { preloadLegacyPage } from './legacy-pages';
import { ConsoleAppearanceProvider } from '../hooks/useConsoleAppearance';

// Wait for capability detection before starting V11. Resolve the module directly
// so the driver handshake isn't held behind a nested Suspense fallback.
function LegacyConsole({ refresh }: { refresh: () => void }) {
  // Keep the resolved module in the Activity's retained state. Query cache
  // eviction while the console is hidden must not replace the user's form.
  const [loaded, setLoaded] = useState<typeof import('./router') | { error: unknown }>();
  useEffect(() => {
    if (loaded) return;
    let active = true;
    void import('./router').then(
      module => { if (active) setLoaded(module); },
      error => { if (active) setLoaded({ error }); },
    );
    return () => { active = false; };
  }, [loaded]);
  if (loaded) {
    if ('error' in loaded) throw loaded.error;
    const Router = loaded.default;
    return <Router />;
  }
  return (
    <ConsoleFrame refresh={refresh} connectionLabel="正在连接">
      <p role="status">正在加载控制台…</p>
    </ConsoleFrame>
  );
}

export default function ConsoleBoot() {
  return <ConsoleAppearanceProvider><ConsoleBootContent /></ConsoleAppearanceProvider>;
}

function ConsoleBootContent() {
  const probe = useV12Status();
  const client = useQueryClient();
  const refresh = () => { void client.invalidateQueries({ queryKey: v12StatusQueryKey }); };
  const status = probe.data;
  const knownLegacy = status?.state === 'inactive';
  const legacyReady = knownLegacy && !probe.isError;

  useEffect(() => {
    if (legacyReady) preloadLegacyPage(window.location.hash.slice(1).split(/[?#]/, 1)[0] ?? '');
  }, [legacyReady]);

  if (knownLegacy) {
    return (
      <>
        <Activity mode={legacyReady ? 'visible' : 'hidden'}>
          <ErrorBoundary fallbackRender={(props) => (
            <ConsoleFrame refresh={refresh} connectionLabel="控制台加载失败">
              {renderPageError(props)}
            </ConsoleFrame>
          )}>
            <LegacyConsole refresh={refresh} />
          </ErrorBoundary>
        </Activity>
        {!legacyReady && (
          <ConsoleFrame refresh={refresh} connectionLabel="驱动状态未知" contentId="console-recovery-content">
            <p role="status">无法读取驱动状态，请刷新重试。</p>
          </ConsoleFrame>
        )}
      </>
    );
  }

  if (status?.state === 'available' || status?.state === 'unavailable') {
    const version = status.state === 'unavailable' ? 'Minifilter'
      : status.driverVersion.startsWith('13.') ? 'V13' : 'V12';
    const connection = probe.isError
      ? { label: '遥测暂未刷新', tone: 'warning' } as const
      : status.state === 'available'
        ? { label: `${version} 遥测在线`, tone: 'success' } as const
        : status.reason === 'port_not_found'
          ? { label: '遥测未启用', tone: 'neutral' } as const
          : { label: '遥测不可用', tone: 'danger' } as const;
    return (
      <ConsoleFrame
        refresh={refresh}
        versionLabel={version}
        connectionLabel={connection.label}
        connectionTone={connection.tone}
      >
        <V12Status status={status} stale={probe.isError} />
      </ConsoleFrame>
    );
  }

  const unknown = status?.state === 'unknown' || probe.isError;
  const message = status?.state === 'unknown'
    ? `无法确认驱动状态（${status.code}）`
    : probe.isError ? '无法读取驱动状态，请刷新重试。' : '正在确认驱动版本…';
  return (
    <ConsoleFrame refresh={refresh} connectionLabel={unknown ? '驱动状态未知' : '待握手'}>
      <p role="status">{message}</p>
    </ConsoleFrame>
  );
}

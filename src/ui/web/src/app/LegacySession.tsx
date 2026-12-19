import { useEffect, type ReactNode } from 'react';
import { useQueryClient } from '@tanstack/react-query';
import { ErrorBoundary } from 'react-error-boundary';
import { useDriverStore, type ConnectionPhase } from '@state/driver-store';
import type { BridgeError } from '@bridge/transport';
import type { RbVersion } from '@protocol/types';
import { useConfirm } from '@state/confirm-store';
import { Button } from '@components/ui/controls';
import GlobalAlertBanner from '@components/GlobalAlertBanner';
import { useToastStore } from '@state/toast-store';
import { useVisibilityAwarePoll } from '../hooks/useVisibilityAwarePoll';
import StatsPoller from './StatsPoller';
import { lazyOverlay } from './lazy-overlay';

const ConfirmDialog = lazyOverlay(() => import('@components/ConfirmDialog'));
const ToastHost = lazyOverlay(() => import('@components/ToastHost'));

function cancelPendingConfirmation() {
  const confirmation = useConfirm.getState();
  if (confirmation.open) confirmation.answer(false);
}

function ConfirmLoadFailure() {
  useEffect(() => {
    // React.lazy retains a rejected import. Resolve each request while this fallback is active.
    const unsubscribe = useConfirm.subscribe(cancelPendingConfirmation);
    cancelPendingConfirmation();
    return unsubscribe;
  }, []);
  return (
    <div role="alert">
      <p>确认窗口加载失败，相关操作已取消。</p>
      <Button tone="secondary" onClick={() => window.location.reload()}>重新加载控制台</Button>
    </div>
  );
}

function LegacyNotices() {
  const confirming = useConfirm((state) => state.open);
  const hasToast = useToastStore((state) => state.items.length > 0);

  return (
    <>
      <ErrorBoundary fallback={<ConfirmLoadFailure />}>
        {confirming && <ConfirmDialog />}
      </ErrorBoundary>
      <ErrorBoundary fallback={<p role="alert">操作提示加载失败。请刷新控制台。</p>}>
        {hasToast && <ToastHost />}
      </ErrorBoundary>
    </>
  );
}

export type LegacySessionState = {
  phase: ConnectionPhase;
  version: RbVersion | null;
  lastError: BridgeError | null;
  connect: () => Promise<void>;
};

export default function LegacySession({ children }: {
  children: (session: LegacySessionState, surfaces: ReactNode) => ReactNode;
}) {
  const phase = useDriverStore((state) => state.phase);
  const version = useDriverStore((state) => state.version);
  const lastError = useDriverStore((state) => state.lastError);
  const connect = useDriverStore((state) => state.connect);
  const queryClient = useQueryClient();
  const verifiedOnline = phase === 'online' && version !== null;

  useEffect(() => { void connect(); }, [connect]);
  useEffect(() => cancelPendingConfirmation, []);
  useEffect(() => useDriverStore.subscribe((current, previous) => {
    if (previous.phase !== 'online' || (current.phase === 'online' && current.version !== null)) return;
    // [FIX 2026-12-13] Cancel before a late reply can affect the new phase.
    void queryClient.cancelQueries({ queryKey: ['rb', 'stats'], exact: true });
    void queryClient.cancelQueries({ queryKey: ['rb', 'volumes'], exact: true });
  }), [queryClient]);

  useVisibilityAwarePoll(
    () => { void connect(); },
    { intervalMs: 5000, enabled: phase === 'offline' || phase === 'degraded' },
  );
  useVisibilityAwarePoll(
    () => { void connect(); },
    { intervalMs: 30000, enabled: verifiedOnline },
  );

  return children(
    { phase, version, lastError, connect },
    <>
      {verifiedOnline && <><StatsPoller /><GlobalAlertBanner /></>}
      <LegacyNotices />
      {(phase === 'offline' || phase === 'degraded') && (
        <div role="status" className="mx-auto flex max-w-6xl items-center gap-2 px-4 py-2">
          <span>{lastError?.message ?? '驱动连接不可用，实时统计已暂停。'}</span>
          <Button tone="secondary" onClick={() => { void connect(); }}>重试连接</Button>
        </div>
      )}
    </>,
  );
}

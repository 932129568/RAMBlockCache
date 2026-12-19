import { afterEach, expect, it, vi } from 'vitest';
import type { Result } from '@bridge/transport';
import type { RbVersion } from '@protocol/types';
import { useDriverStore } from './driver-store';

const initial = useDriverStore.getInitialState();

afterEach(() => {
  useDriverStore.setState(initial);
});

it('shares the startup handshake and allows a later reconnect after failure', async () => {
  let finish!: (result: Result<RbVersion>) => void;
  const getVersion = vi.fn(() => new Promise<Result<RbVersion>>((resolve) => { finish = resolve; }));
  useDriverStore.setState({ transport: { ...initial.transport, getVersion } as typeof initial.transport });

  const first = useDriverStore.getState().connect();
  const second = useDriverStore.getState().connect();
  expect(second).toBe(first);
  await Promise.resolve();
  expect(getVersion).toHaveBeenCalledTimes(1);
  expect(useDriverStore.getState().phase).toBe('connecting');
  finish({ ok: false, error: { code: 'UNREACHABLE', message: 'offline' } });
  await Promise.all([first, second]);
  expect(useDriverStore.getState().phase).toBe('offline');
  useDriverStore.getState().reportSuccess();
  expect(useDriverStore.getState()).toMatchObject({
    phase: 'offline',
    version: null,
    lastError: { code: 'UNREACHABLE' },
  });

  const retry = useDriverStore.getState().connect();
  await Promise.resolve();
  expect(getVersion).toHaveBeenCalledTimes(2);
  const version = { ProtocolVersion: 106 } as RbVersion;
  finish({ ok: true, value: version });
  await retry;
  expect(useDriverStore.getState()).toMatchObject({ phase: 'online', version, lastError: null });
});

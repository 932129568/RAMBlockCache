import { useQuery } from '@tanstack/react-query';
import { decodeV12Status, type V12Status } from '@protocol/v12-status';

class V12SampleBusy extends Error {}

export const v12StatusQueryKey = ['rb', 'v12-status'] as const;

function telemetryDisabled(status: V12Status | undefined): boolean {
  return status?.state === 'unavailable' && status.reason === 'port_not_found';
}

async function fetchV12Status(signal: AbortSignal) {
  const response = await fetch('/rb/v12/status', {
    signal: AbortSignal.any([signal, AbortSignal.timeout(1500)]),
  });
  if (response.status === 404) return { state: 'inactive' } as const;
  if (response.status === 503) {
    const detail = await response.json().catch(() => null);
    if (detail && typeof detail === 'object' && 'error' in detail && detail.error === 'v12_sample_busy') {
      throw new V12SampleBusy();
    }
  }
  if (!response.ok) throw new Error(`V12 状态请求失败 (${response.status})`);
  return decodeV12Status(await response.json());
}

export function useV12Status() {
  return useQuery({
    queryKey: v12StatusQueryKey,
    queryFn: ({ signal }) => fetchV12Status(signal),
    refetchInterval: (query) => {
      const status = query.state.data;
      if (query.state.status === 'error' || status?.state === 'unknown' || telemetryDisabled(status)) return 5000;
      return status?.state === 'available' || status?.state === 'unavailable' ? 2000 : 30000;
    },
    refetchIntervalInBackground: false,
    refetchOnWindowFocus: (query) => telemetryDisabled(query.state.data),
    retry: (count, error) => count < 2 && error instanceof V12SampleBusy,
    retryDelay: 125,
  });
}

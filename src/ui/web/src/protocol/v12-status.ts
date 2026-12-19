const admissionKeys = [
  'openOptions', 'openSections', 'openAdmitted',
  'readFlags', 'readRange', 'readContext', 'readStream', 'readBuffer',
] as const;

const detailKeys = ['readNoFullBlock', 'openMissingSections', 'openDataSection', 'openImageSection'] as const;
export type V12Admission = Record<typeof admissionKeys[number], string>
  & Partial<Record<typeof detailKeys[number], string>>;

function isAdmission(value: unknown): value is V12Admission {
  return value !== null && typeof value === 'object' && !Array.isArray(value)
    && admissionKeys.every(key => isCounter((value as Record<string, unknown>)[key]))
    && detailKeys.every(key => !(key in value) || isCounter((value as Record<string, unknown>)[key]));
}

type V12Available = {
  state: 'available';
  driverVersion: string;
  cacheBudgetMb: number;
  blockBytes: number;
  readEnabled: boolean;
  writeBackEnabled: boolean;
  l2Enabled: boolean;
  eligibleReadRequests: string;
  readHits: string;
  readHitBytes: string;
  cacheBytes: string;
  admission?: V12Admission;
};

type V12Unavailable = { state: 'unavailable'; reason: string; code: string };
export type ActiveV12 = V12Available | V12Unavailable;
export type V12Status = ActiveV12 | { state: 'inactive' } | { state: 'unknown'; reason: string; code: string };

const MAX_COUNTER = '18446744073709551615';

function isCounter(value: unknown): value is string {
  return typeof value === 'string' && value.length > 0 && !/[^0-9]/.test(value)
    && (value.length === 1 || value[0] !== '0')
    && (value.length < MAX_COUNTER.length || (value.length === MAX_COUNTER.length && value <= MAX_COUNTER));
}

function isFiniteNumber(value: unknown): value is number {
  return typeof value === 'number' && Number.isFinite(value);
}

export function decodeV12Status(value: unknown): V12Status {
  if (value === null || typeof value !== 'object' || Array.isArray(value)) {
    throw new Error('无效的 V12 状态响应');
  }
  const { state, reason, code } = value as Record<string, unknown>;
  if (state === 'inactive') return { state };
  if ((state === 'unknown' || state === 'unavailable') && typeof reason === 'string' && typeof code === 'string') {
    return { state, reason, code };
  }

  if (state === 'available') {
    const {
      driverVersion, cacheBudgetMb, blockBytes, readEnabled, writeBackEnabled, l2Enabled,
      eligibleReadRequests, readHits, readHitBytes, cacheBytes, admission,
    } = value as Record<string, unknown>;
    if (typeof driverVersion === 'string' && isFiniteNumber(cacheBudgetMb) && isFiniteNumber(blockBytes)
        && typeof readEnabled === 'boolean' && typeof writeBackEnabled === 'boolean' && typeof l2Enabled === 'boolean'
        && isCounter(eligibleReadRequests) && isCounter(readHits) && isCounter(readHitBytes) && isCounter(cacheBytes)) {
      return {
        state, driverVersion, cacheBudgetMb, blockBytes, readEnabled, writeBackEnabled, l2Enabled,
        eligibleReadRequests, readHits, readHitBytes, cacheBytes,
        ...(isAdmission(admission) ? { admission } : {}),
      };
    }
  }
  throw new Error('无效的 V12 状态响应');
}

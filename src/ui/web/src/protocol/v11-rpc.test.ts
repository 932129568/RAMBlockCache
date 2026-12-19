import { describe, expect, it } from 'vitest';
import { appliedConfigSchema, configSchema, statsSchema, volumeListSchema } from './v11-rpc';
import { RB_CONFIG_FIELDS } from './rb-config.generated';

describe('V11 RPC response', () => {
  const config = { Enabled: 1, WriteBack: 0, CacheSizeMB: 256, BlockSize: 4096 };

  it('normalizes missing legacy counters and bounds stripe payloads to the driver layout', () => {
    const stats = {
      ReadReq: 0, ReadHit: 0, ReadBytes: 0, ReadHitBytes: 0, CurBytes: 0, DirtyBytes: 0,
      Enabled: 1, SafeMode: 0, PanicActive: 0, EffectiveCacheMB: 0, TrimCount: 0,
      CacheReadLatencyUs: 0, DiskReadLatencyUs: 0,
      CacheReadLatP50Us: 0, CacheReadLatP95Us: 0, CacheReadLatP99Us: 0,
      DiskReadLatP50Us: 0, DiskReadLatP95Us: 0, DiskReadLatP99Us: 0,
    };
    expect(statsSchema.parse(stats)).toMatchObject({ StripeRead: [], StripeWrite: [], ChunkCount: 0, WbFlush: 0 });
    expect(statsSchema.safeParse({ ...stats, StripeCount: 64, StripeRead: Array(64).fill(0) }).success).toBe(true);
    for (const invalid of [{ StripeCount: 65 }, { StripeRead: [null] }, { StripeWrite: Array(65).fill(0) }]) {
      expect(statsSchema.safeParse({ ...stats, ...invalid }).success).toBe(false);
    }
  });

  it('defaults absent legacy fields and retains bridge extension fields', () => {
    expect(configSchema.parse({ ...config, Extension: 7 })).toEqual({
      ...config, Extension: 7, TinyLFU: 0,
    });
  });

  it('rejects malformed values even when the field has a legacy default', () => {
    expect(configSchema.safeParse({ ...config, TinyLFU: null }).success).toBe(false);
    expect(configSchema.safeParse({ ...config, BlockSize: '4096' }).success).toBe(false);
  });

  it('only accepts a complete write receipt and leaves legacy replies to the readback path', () => {
    const allFields = Object.fromEntries(
      RB_CONFIG_FIELDS.map(({ name, kind }) => [name, kind === 'u32' ? 0 : []]),
    );
    expect(appliedConfigSchema.safeParse({ ...allFields, ...config }).success).toBe(true);
    for (const reply of [null, 'AAAA', config, undefined, { ...allFields, DirtyLowPct: -1 }]) {
      expect(appliedConfigSchema.safeParse(reply).success).toBe(false);
    }
  });

  it('identifies a missing field in a nested response', () => {
    const result = volumeListSchema.safeParse({
      Count: 1, Items: [{ Letter: 'C' }],
    });
    expect(result.success).toBe(false);
    if (!result.success) expect(result.error.issues[0]?.path).toEqual(['Items', 0, 'Attached']);
  });
});

// src/ui/web/src/features/volumes/volume-facts.test.ts
//
// 旁路原因判定的判据网。
// 重点：枚举值必须与驱动源码同一编号空间（0..12），文案必须能说清"为什么"，
// 且「只开一个方向」时必须标记 mismatch —— 这是驱动展示侧与实际 I/O 路径
// 已知不一致的地方（rbfeat.c:862-868 vs rbio.c:436-443）。

import { describe, expect, it } from 'vitest';
import type { RbVolumeInfo } from '@protocol/types';
import {
  BYPASS_TEXT,
  deriveVolumeVerdict,
  l2OwnerText,
  parseL2Config,
  writemodeText,
} from './volume-facts';

const VOL = (patch: Partial<RbVolumeInfo> = {}): RbVolumeInfo => ({
  Letter: 'D',
  Attached: 1,
  ReadEnabled: 1,
  WriteEnabled: 1,
  IsSystem: 0,
  CapacityMB: 500_000,
  FreeMB: 0,
  Bound: 1,
  WriteMode: 0,
  LogicalSectorBytes: 512,
  PhysicalSectorBytes: 4096,
  ...patch,
});

const CFG = { Enabled: 1, ReadCacheEnabled: 1, WriteCacheEnabled: 1 };

describe('原因码文案表', () => {
  it('覆盖 0..12 全部编号（与 rb_common.h:92-100 + rbfeat.c:845-880 对应）', () => {
    const codes = Object.keys(BYPASS_TEXT).map(Number).sort((a, b) => a - b);
    expect(codes).toEqual([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12]);
    for (const c of codes) {
      expect(BYPASS_TEXT[c]?.text.length ?? 0).toBeGreaterThan(6);
    }
  });

  it('写模式文案三档齐全，未知值不抛错', () => {
    expect(writemodeText(0)).toBe('直写');
    expect(writemodeText(1)).toBe('回写');
    expect(writemodeText(2)).toBe('跟随全局');
    expect(writemodeText(99)).toBe('跟随全局');
  });
});

describe('deriveVolumeVerdict', () => {
  it('配置未取到：pending，不冒充任何原因码', () => {
    const r = deriveVolumeVerdict({ volume: VOL(), cfg: null, panic: false, safeMode: false });
    expect(r.code).toBe(-1);
    expect(r.basis).toBe('pending');
    expect(r.text).toContain('配置尚未取到');
  });

  it('熔断：code 3，两个方向都不可用', () => {
    const r = deriveVolumeVerdict({ volume: VOL(), cfg: CFG, panic: true, safeMode: false });
    expect(r.code).toBe(3);
    expect(r.readUsable).toBe(false);
    expect(r.writeUsable).toBe(false);
  });

  it('安全模式：只说写直写，读仍可命中', () => {
    const r = deriveVolumeVerdict({ volume: VOL(), cfg: CFG, panic: false, safeMode: true });
    expect(r.code).toBe(3);
    expect(r.readUsable).toBe(true);
    expect(r.text).toContain('读缓存仍可命中');
  });

  it('系统卷：code 1（可手动接管，所以方向仍按开关计算）', () => {
    const r = deriveVolumeVerdict({ volume: VOL({ IsSystem: 1 }), cfg: CFG, panic: false, safeMode: false });
    expect(r.code).toBe(1);
    expect(r.readUsable).toBe(true);
  });

  it('未接管：code 2', () => {
    const r = deriveVolumeVerdict({ volume: VOL({ Attached: 0 }), cfg: CFG, panic: false, safeMode: false });
    expect(r.code).toBe(2);
    expect(r.readUsable).toBe(false);
  });

  it('未绑定：code 6（不谎称知道几何状态）', () => {
    const r = deriveVolumeVerdict({ volume: VOL({ Bound: 0 }), cfg: CFG, panic: false, safeMode: false });
    expect(r.code).toBe(6);
    expect(r.text).toContain('GeometryValid');
  });

  it('总开关关闭：code 7，与单卷开关无关', () => {
    const r = deriveVolumeVerdict({
      volume: VOL(),
      cfg: { ...CFG, Enabled: 0 },
      panic: false,
      safeMode: false,
    });
    expect(r.code).toBe(7);
    expect(r.text).toContain('总开关');
  });

  it('只开读：展示侧判整卷不可加速，实际读仍可用 ⇒ mismatch', () => {
    const r = deriveVolumeVerdict({
      volume: VOL({ WriteEnabled: 0 }),
      cfg: CFG,
      panic: false,
      safeMode: false,
    });
    expect(r.code).toBe(7);
    expect(r.readUsable).toBe(true);
    expect(r.writeUsable).toBe(false);
    expect(r.mismatch).toBe(true);
    expect(r.text).toContain('读方向仍可命中');
  });

  it('只开写：同样 mismatch，但方向相反', () => {
    const r = deriveVolumeVerdict({
      volume: VOL({ ReadEnabled: 0 }),
      cfg: CFG,
      panic: false,
      safeMode: false,
    });
    expect(r.mismatch).toBe(true);
    expect(r.writeUsable).toBe(true);
    expect(r.text).toContain('写方向仍可命中');
  });

  it('读写都开：code 0 可加速，不报 mismatch', () => {
    const r = deriveVolumeVerdict({ volume: VOL(), cfg: CFG, panic: false, safeMode: false });
    expect(r.code).toBe(0);
    expect(r.mismatch).toBe(false);
    expect(r.readUsable).toBe(true);
    expect(r.writeUsable).toBe(true);
    // 必须承认"请求级原因（8-12）未导出"，不能承诺每笔 I/O 都命中
    expect(r.text).toContain('8-12');
  });

  it('读写都关：无可用方向，不算 mismatch（展示与实际一致）', () => {
    const r = deriveVolumeVerdict({
      volume: VOL({ ReadEnabled: 0, WriteEnabled: 0 }),
      cfg: CFG,
      panic: false,
      safeMode: false,
    });
    expect(r.code).toBe(7);
    expect(r.mismatch).toBe(false);
    expect(r.readUsable).toBe(false);
    expect(r.writeUsable).toBe(false);
  });

  it('全局读开关关闭也能被识别为只影响读方向', () => {
    const r = deriveVolumeVerdict({
      volume: VOL(),
      cfg: { ...CFG, ReadCacheEnabled: 0 },
      panic: false,
      safeMode: false,
    });
    expect(r.readUsable).toBe(false);
    expect(r.writeUsable).toBe(true);
    expect(r.mismatch).toBe(true);
  });
});

describe('L2 归属解析', () => {
  it('解析 rbfeatctl l2 status 首行（rbfeatctl.c:309 的格式串）', () => {
    const raw = 'L2 config: letter=D sizeGB=16 flagsL2=on\r\nL2 state : active (L2State=1)';
    expect(parseL2Config(raw)).toEqual({ letter: 'D', sizeGB: 16, enabled: true });
  });

  it('letter=- 表示未配置，不当成盘符', () => {
    expect(parseL2Config('L2 config: letter=- sizeGB=32 flagsL2=off')).toEqual({
      letter: null,
      sizeGB: 32,
      enabled: false,
    });
  });

  it('解析失败返回 null（不猜）', () => {
    expect(parseL2Config('rbfeatctl.exe not found (payload layout?)')).toBeNull();
    expect(parseL2Config('')).toBeNull();
  });

  it('归属文案三态', () => {
    expect(l2OwnerText(null, 'D').badge).toContain('未提供');
    expect(l2OwnerText({ letter: 'D', sizeGB: 16, enabled: false }, 'D').badge).toBe('L2 关闭');
    expect(l2OwnerText({ letter: 'D', sizeGB: 16, enabled: true }, 'D').badge).toContain('容器所在卷');
    expect(l2OwnerText({ letter: 'E', sizeGB: 16, enabled: true }, 'D').badge).toContain('非 L2 卷');
  });
});

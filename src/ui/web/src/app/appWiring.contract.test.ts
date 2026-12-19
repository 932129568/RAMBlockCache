// @vitest-environment node
// src/ui/web/src/app/appWiring.contract.test.ts
// 共享窗口框架必须调用 useNativeGlassSync，保持宿主与页面玻璃区域同步。
// main.tsx 必须导入 liquid-glass-v11.css，杜绝空转孤岛与 V10 残留引用。

import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, resolve } from 'node:path';
import { describe, expect, it } from 'vitest';

const here = dirname(fileURLToPath(import.meta.url));
const webRoot = resolve(here, '../..');

const readRel = (p: string): string => readFileSync(resolve(webRoot, p), 'utf8');

describe('共享窗口框架接线契约', () => {
  const appSrc = readRel('src/app/ConsoleFrame.tsx');
  const mainSrc = readRel('src/main.tsx');
  const syncSrc = readRel('src/hooks/useNativeGlassSync.ts');

  it('W1 useNativeGlassSync 既被 import 也被真实调用', () => {
    expect(appSrc).toMatch(/import\s*\{[^}]*useNativeGlassSync[^}]*\}\s*from\s*['"][^'"]*useNativeGlassSync['"]/);
    const callLines = appSrc
      .split('\n')
      .filter((l) => /useNativeGlassSync\s*\(/.test(l) && !/^\s*(\/\/|\*|\/\*)/.test(l));
    expect(callLines.length).toBeGreaterThan(0);
  });

  it('W2 不再引用已隔离的 V10 LiquidGlassFilter 与 useLiquidWave', () => {
    expect(appSrc).not.toMatch(/LiquidGlassFilter|useLiquidWave/);
  });

  it('W3 main.tsx 已引入 liquid-glass-v11.css 且 hook 使用 RBC_GLASS_ROI_SYNC / RBC_APCA_POLARITY', () => {
    expect(mainSrc).toMatch(/liquid-glass-v11\.css/);
    expect(syncSrc).toMatch(/RBC_GLASS_ROI_SYNC/);
    expect(syncSrc).toMatch(/RBC_APCA_POLARITY/);
  });
});

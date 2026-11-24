/// <reference types="node" />
// src/ui/web/src/styles/tokens.usage.contract.test.ts
//
// 判据：页面与分层样式里**用到的每一个** var(--rbc-*) 都必须在 tokens.css 里
// 真实声明。
//
// 为什么需要这条
// --------------
// 本仓历史上出现过 `--rbc-text-muted`（全仓 0 定义）与 `--rbc-ok-fg`
// （只用不定义，`var()` 整条失效、文字渲染成继承色）两次事故。它们的共同点是
// **构建期零报错**：CSS 变量缺失不是编译错误，浏览器只会把整条声明丢掉，
// 表现为"某个颜色/圆角莫名其妙不生效"，排查成本极高。
// 所以把"用量 ⊆ 声明"变成可执行断言，而不是靠 review 时肉眼 grep。
//
// 两个允许的例外（运行期由 JS 写入，tokens.css 不可能声明）：
//   --rbc-impact-x / --rbc-impact-y / --rbc-impact-glow  ← useLiquidGlassPointer
//   --rbc-rim-angle                                       ← 同 hook 的偏转角
// 例外必须显式列在这里，新增一个就等于承认"这是运行期变量"，不能悄悄放过。

import { readFileSync, readdirSync, statSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join, resolve } from 'node:path';
import { describe, expect, it } from 'vitest';

const here = dirname(fileURLToPath(import.meta.url));
const srcRoot = resolve(here, '..');

const RUNTIME_SET = new Set([
  '--rbc-impact-x',
  '--rbc-impact-y',
  '--rbc-impact-glow',
  '--rbc-rim-angle',
]);

const stripComments = (text: string): string => text.replace(/\/\*[\s\S]*?\*\//g, '');

const tokensCss = readFileSync(join(here, 'tokens.css'), 'utf8');
const declared = new Set(
  Array.from(stripComments(tokensCss).matchAll(/(--rbc-[a-z0-9-]+)\s*:/g), (m) => m[1] ?? ''),
);

const collectUsage = (files: string[]): Map<string, Set<string>> => {
  const usage = new Map<string, Set<string>>();
  for (const file of files) {
    const text = readFileSync(file, 'utf8');
    for (const m of text.matchAll(/var\(\s*(--rbc-[a-z0-9-]+)/g)) {
      const name = m[1];
      if (!name) continue;
      const set = usage.get(name) ?? new Set<string>();
      set.add(file.slice(srcRoot.length + 1));
      usage.set(name, set);
    }
  }
  return usage;
};

const walk = (dir: string, out: string[]): string[] => {
  for (const entry of readdirSync(dir)) {
    const full = join(dir, entry);
    const st = statSync(full);
    if (st.isDirectory()) {
      walk(full, out);
    } else if (/\.(tsx|ts|css)$/.test(entry) && !/\.test\./.test(entry)) {
      out.push(full);
    }
  }
  return out;
};

describe('设计令牌用量契约（零死链）', () => {
  it('tokens.css 至少声明了 100 个 --rbc-* 令牌（防止本测试因为解析失败而空跑）', () => {
    expect(declared.size).toBeGreaterThan(100);
  });

  it('features / components / styles(tiers.css) 里用到的令牌全部已声明', () => {
    const files = [
      ...walk(join(srcRoot, 'features'), []),
      ...walk(join(srcRoot, 'components'), []),
      join(srcRoot, 'styles', 'tiers.css'),
    ];
    const usage = collectUsage(files);
    const missing: string[] = [];
    for (const [name, where] of usage) {
      if (declared.has(name)) continue;
      if (RUNTIME_SET.has(name)) continue;
      missing.push(`${name}（用于 ${Array.from(where).join(', ')}）`);
    }
    expect(missing, `以下令牌从未在 tokens.css 声明，var() 会整条失效：\n${missing.join('\n')}`).toEqual([]);
  });
});

import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { brotliCompressSync, constants, gzipSync } from 'node:zlib';
// [U3 2026-11-19] 从 'vitest/config' 取 defineConfig：vite 官方的 defineConfig 类型里
// 没有 test 字段，直接塞 test 会 TS2769 报错（"test does not exist in UserConfigExport"）。
// 这是本轮改配置时踩到的真错，不是风格偏好。
import { defineConfig } from 'vitest/config';
import react from '@vitejs/plugin-react';
import checker from 'vite-plugin-checker';

// 路径别名必须与 tsconfig.json 的 paths 完全一致，否则构建与类型检查会出现两套解析结果。
// [FIX 2026-10-31] Windows 下 URL.pathname 产生 "/C:/..." 前导斜杠形式，
// 别名匹配会失配，必须经 fileURLToPath 转成本地路径。
export default defineConfig({
  plugins: [
    react(),
    // [库适配] dev 覆盖层实时类型检查（tsc 错误直接浮在页面上，不再埋到终端）
    checker({ typescript: { tsconfigPath: './tsconfig.json' } }),
    {
      name: 'rbc-compressed-assets',
      apply: 'build',
      enforce: 'post',
      writeBundle(options, bundle) {
        if (!options.dir) return;
        for (const output of Object.values(bundle)) {
          if (!/^assets\/.+-[\w-]{8}\.(js|css)$/.test(output.fileName)) continue;
          // Read the final bytes after Vite rewrites dynamic-import preloads.
          const file = join(options.dir, output.fileName);
          const bytes = readFileSync(file);
          if (bytes.length < 1024) continue;
          const gzip = gzipSync(bytes, { level: 9 });
          if (gzip.length < bytes.length) {
            writeFileSync(file + '.gz', gzip);
          }
          const brotli = brotliCompressSync(bytes, {
            params: { [constants.BROTLI_PARAM_QUALITY]: 9, [constants.BROTLI_PARAM_MODE]: constants.BROTLI_MODE_TEXT },
          });
          if (brotli.length < bytes.length) {
            writeFileSync(file + '.br', brotli);
          }
        }
      },
    },
  ],
  resolve: {
    alias: {
      '@protocol': fileURLToPath(new URL('./src/protocol', import.meta.url)),
      '@bridge': fileURLToPath(new URL('./src/bridge', import.meta.url)),
      '@state': fileURLToPath(new URL('./src/state', import.meta.url)),
      '@features': fileURLToPath(new URL('./src/features', import.meta.url)),
      '@app': fileURLToPath(new URL('./src/app', import.meta.url)),
      '@components': fileURLToPath(new URL('./src/components', import.meta.url)),
      '@lib': fileURLToPath(new URL('./src/lib', import.meta.url)),
    },
  },
  server: {
    port: 5178,
    strictPort: true,
    proxy: {
      // 浏览器侧只与同机桥接服务通信，不直接触碰驱动设备。
      // 当前 Rust 桥接在 /rb 下注册控制和遥测路由。
      '/rb': {
        target: 'http://127.0.0.1:5199',
        changeOrigin: false,
      },
    },
  },
  /* [U3 2026-11-19] 测试池显式指定 threads，不用默认 forks。
   *
   * 实测（本机 Windows / Node v27.0.0-alpha）：
   *   - forks 池：**既有** src/lib/liquidWaveCore.test.ts 单文件 10 次里 2 次卡死，
   *     报 "[vitest-pool] Timeout terminating forks worker"，进程退出码 124；
   *   - threads 池：同一文件 10/10 通过，全量 16 文件 113 用例 6/6 稳定 3-4 s。
   * 排除本轮新增的 4 个测试文件后仍能复现 ⇒ 这是**既有基础设施缺陷**，与 U3 无关。
   *
   * 危害不只是慢：worker 拆解超时会让 CI 随机变红，把"改动引入回归"的判断污染成
   * 噪声，比不跑测试更危险。因此在配置层钉死，而不是靠每次命令行加 --pool。
   * 若将来要回去用 forks，必须先在 Windows 上跑够 30 次无挂起再改。 */
  test: {
    pool: 'threads',
  },
  build: {
    target: 'es2022',
    sourcemap: false,
    // 让 Rolldown 按路由依赖分包，收益页图表和设置页表单随页面按需加载。
  },
});

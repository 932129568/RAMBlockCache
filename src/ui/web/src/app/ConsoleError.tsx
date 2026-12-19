import { useEffect } from 'react';
import type { FallbackProps } from 'react-error-boundary';
import { Button } from '@components/ui/controls';

export default function renderPageError({ error, resetErrorBoundary }: FallbackProps) {
  if (isStaleChunkError(error)) return <StaleChunkRecovery />;
  return (
    <div className="rbc-card flex flex-col items-start gap-3 p-6" role="alert">
      <h2 className="text-sm font-medium" style={{ color: 'var(--rbc-danger-fg)' }}>
        页面渲染异常
      </h2>
      <pre className="max-h-40 overflow-auto font-mono text-xs" style={{ color: 'var(--rbc-text-tertiary)' }}>
        {(error as Error).message}
      </pre>
      <Button tone="secondary" onClick={resetErrorBoundary}>重试渲染</Button>
    </div>
  );
}

/**
 * [UI-2026-11-12] 「构建产物已更新」自愈。
 *
 * 现象（本轮实测）：`vite build` 重新生成 dist 后，已经打开的控制台仍持有旧
 * `index-*.js` 里的 chunk 名表；点侧栏切到懒加载路由时请求
 * `/assets/VolumesPage-<旧hash>.js` → 404 → 路由抛
 * `Failed to fetch dynamically imported module`，ErrorBoundary 显示
 * 「页面渲染异常 / 重试渲染」。但**重试永远失败**——它拿的还是同一张旧表。
 *
 * 唯一出路是整页 reload（重新拉 index.html 拿到新表）。这里是本地桥接服务的
 * 控制台，dist 会被反复重建，所以必须自动恢复而不是让用户对着红色报错发愣。
 * 用 sessionStorage 记一次时间戳，15 秒内不重复自动 reload。无法保存状态时
 * 由用户手动重试。
 */
function StaleChunkRecovery() {
  useEffect(() => {
    const key = 'rbc.staleChunkRetryAt';
    try {
      const now = Date.now();
      const last = Number(window.sessionStorage.getItem(key) ?? 0);
      if (Number.isFinite(last) && now - last < 15000) return;
      window.sessionStorage.setItem(key, String(now));
    } catch {
      return;
    }
    window.location.reload();
  }, []);
  return (
    <div className="rbc-card flex flex-col items-start gap-3 p-6 text-sm" role="alert">
      <p>控制台资源加载失败。</p>
      <Button tone="secondary" onClick={() => window.location.reload()}>重新加载控制台</Button>
    </div>
  );
}

/** 识别「chunk 已失效」这一类错误（不同打包器/浏览器措辞不同） */
function isStaleChunkError(err: unknown): boolean {
  const m = String((err as Error)?.message ?? '');
  return /dynamically imported module|Importing a module script failed|ChunkLoadError|Loading chunk \d+ failed/i.test(m);
}

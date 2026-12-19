import { createHashRouter, Navigate, RouterProvider } from 'react-router';
import { useEffect, useState, type ComponentType } from 'react';
import App from './App';
import { legacyPages, loadedLegacyPage, loadLegacyPage } from './legacy-pages';
import '../styles/tiers.css';

// 采用 Hash 路由：本地桌面场景可能以 file:// 或自定义 scheme 加载，
// Browser 路由在非 HTTP 环境下会失配。六页全部实装（2026-10-31）。
function PageFallback() {
  return (
    <div style={{ padding: 32, color: 'var(--rbc-text-secondary, #666)' }}>
      加载页面…
    </div>
  );
}

/**
 * [FIX 2026-12-15] 路由页改用普通状态装载，不再走 React.lazy + Suspense。
 * Suspense 在 fallback 提交后会节流最多 300 ms 才揭示内容，导致 V11 首屏
 * 和每次首次进入页面都白白多等约 300 ms。装载完成前显示同款 PageFallback，
 * 失败时把错误抛给 App 的 ErrorBoundary（与原先 lazy 抛错路径一致）。
 * 已装载的页面直接从共享缓存取，重访不再闪 fallback。
 */
function LegacyRoute({ page }: { page: keyof typeof legacyPages }) {
  const [Loaded, setLoaded] = useState<ComponentType | null>(() => loadedLegacyPage(page) ?? null);
  const [error, setError] = useState<unknown>(null);

  useEffect(() => {
    if (Loaded) return;
    let active = true;
    void loadLegacyPage(page).then(
      (component) => { if (active) setLoaded(() => component); },
      (reason: unknown) => { if (active) setError(reason); },
    );
    return () => { active = false; };
  }, [page, Loaded]);

  if (error) throw error;
  if (!Loaded) return <PageFallback />;
  return <Loaded />;
}

const router = createHashRouter([
  {
    path: '/',
    element: <App />,
    children: [
      { index: true, element: <Navigate to="/status" replace /> },
      ...Object.keys(legacyPages).map((path) => ({
        path,
        element: <LegacyRoute key={path} page={path as keyof typeof legacyPages} />,
      })),
      { path: '*', element: <Navigate to="/status" replace /> },
    ],
  },
]);

export default function LegacyConsole() {
  return <RouterProvider router={router} />;
}

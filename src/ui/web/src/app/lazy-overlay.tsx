import { useEffect, useState, type ComponentType } from 'react';

/**
 * [FIX 2026-12-15] Load an overlay component on demand without React.lazy + Suspense.
 *
 * React throttles a Suspense reveal for up to 300 ms after its fallback commits.
 * With `fallback={null}` the first CommandPalette open still took ~345 ms even
 * though its chunk is 0.7 kB; ConfirmDialog and ToastHost share the same path.
 * This helper renders nothing until the module resolves, throws load failures
 * into the surrounding ErrorBoundary exactly like lazy(), and keeps the module
 * cached for later opens. A rejected load stays rejected until remount.
 */
export function lazyOverlay<P extends object>(
  load: () => Promise<{ default: ComponentType<P> }>,
) {
  let cached: ComponentType<P> | null = null;
  let pending: Promise<ComponentType<P>> | null = null;

  function start(): Promise<ComponentType<P>> {
    if (cached) return Promise.resolve(cached);
    if (!pending) {
      pending = load().then(
        (module) => {
          cached = module.default;
          pending = null;
          return module.default;
        },
        (error: unknown) => {
          pending = null;
          throw error;
        },
      );
    }
    return pending;
  }

  return function LazyOverlay(props: P) {
    const [Loaded, setLoaded] = useState<ComponentType<P> | null>(() => cached);
    const [error, setError] = useState<unknown>(null);

    useEffect(() => {
      if (Loaded) return;
      let active = true;
      void start().then(
        (component) => { if (active) setLoaded(() => component); },
        (reason: unknown) => { if (active) setError(reason); },
      );
      return () => { active = false; };
    }, [Loaded]);

    if (error) throw error;
    if (!Loaded) return null;
    return <Loaded {...props} />;
  };
}

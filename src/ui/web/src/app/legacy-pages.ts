import type { ComponentType } from 'react';

export const legacyPages = {
  status: () => import('@features/status/StatusPage'),
  volumes: () => import('@features/volumes/VolumesPage'),
  benefit: () => import('@features/benefit/BenefitPage'),
  diagnostics: () => import('@features/diagnostics/DiagnosticsPage'),
  emergency: () => import('@features/emergency/EmergencyPage'),
  settings: () => import('@features/settings/SettingsPage'),
};

type LegacyPageName = keyof typeof legacyPages;

const loadedPages = new Map<LegacyPageName, ComponentType>();
const pendingPages = new Map<LegacyPageName, Promise<ComponentType>>();

function pageName(pathname: string): LegacyPageName {
  const segment = pathname.toLowerCase().replace(/^\/|\/+$/g, '');
  return Object.hasOwn(legacyPages, segment) ? segment as LegacyPageName : 'status';
}

/** Component already resolved for this route; revisits can render without a fallback frame. */
export function loadedLegacyPage(pathname: string): ComponentType | undefined {
  return loadedPages.get(pageName(pathname));
}

/**
 * [FIX 2026-12-15] Load a route component without React.lazy + Suspense.
 * React throttles a Suspense reveal for up to 300 ms after the fallback commits.
 * With lazy routes that fired on every first visit and on the V11 first screen:
 * the fallback appeared at ~180 ms, data was ready by ~240 ms, and the page
 * still waited until ~500 ms (route switches ~350 ms instead of ~40 ms).
 * Plain state plus this shared cache keeps the same error contract (failures
 * reject into the page error boundary and retry on the next visit).
 */
export function loadLegacyPage(pathname: string): Promise<ComponentType> {
  const name = pageName(pathname);
  const ready = loadedPages.get(name);
  if (ready) return Promise.resolve(ready);
  const existing = pendingPages.get(name);
  if (existing) return existing;
  const pending = legacyPages[name]().then(
    (module) => {
      loadedPages.set(name, module.default);
      pendingPages.delete(name);
      return module.default;
    },
    (error: unknown) => {
      pendingPages.delete(name);
      throw error;
    },
  );
  pendingPages.set(name, pending);
  return pending;
}

export function preloadLegacyPage(pathname: string) {
  // React's route boundary handles failures when the matching page is rendered.
  void loadLegacyPage(pathname).catch(() => {});
}

/**
 * [FIX 2026-12-15] Warm the remaining route chunks once the active page is on
 * screen. Keyboard shortcuts (Alt+1..6) and the command palette cannot rely on
 * hover prefetch, so idle warming keeps their first visit free of the fallback
 * frame as well. Failures stay silent; the next real visit retries and reports.
 */
export function preloadOtherLegacyPages(activePath: string) {
  const active = pageName(activePath);
  for (const name of Object.keys(legacyPages) as LegacyPageName[]) {
    if (name === active || loadedPages.has(name)) continue;
    void loadLegacyPage(name).catch(() => {});
  }
}

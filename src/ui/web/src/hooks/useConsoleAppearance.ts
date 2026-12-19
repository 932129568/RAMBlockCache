import { createContext, createElement, useContext, useEffect, useState, type ReactNode } from 'react';

const GLASS_PRESETS = ['clear', 'balanced', 'privacy'] as const;
const AppearanceContext = createContext<ReturnType<typeof useAppearanceState> | null>(null);

function useAppearanceState() {
  const [compactMode, setCompactMode] = useState(() => {
    try { return window.localStorage.getItem('rbc-compact') === '1'; } catch { return false; }
  });
  const [accentTheme, setAccentTheme] = useState<'amber' | 'azure' | 'emerald'>(() => {
    try {
      const s = window.localStorage.getItem('rbc-accent-theme');
      if (s === 'amber' || s === 'azure' || s === 'emerald') return s;
    } catch { /* ignore */ }
    return 'amber';
  });
  const [glassPreset, setGlassPreset] = useState<(typeof GLASS_PRESETS)[number]>(() => {
    try {
      const saved = window.localStorage.getItem('rbc-glass-preset');
      if (saved === 'clear' || saved === 'balanced' || saved === 'privacy') return saved;
    } catch { /* ignore */ }
    return 'balanced';
  });

  const cycleGlassPreset = () => setGlassPreset((current) =>
    GLASS_PRESETS[(GLASS_PRESETS.indexOf(current) + 1) % GLASS_PRESETS.length] ?? 'balanced',
  );

  useEffect(() => {
    document.documentElement.dataset.rbcGlassPreset = glassPreset;
    try { window.localStorage.setItem('rbc-glass-preset', glassPreset); } catch { /* ignore */ }
    const val = glassPreset === 'clear' ? 0.15 : glassPreset === 'privacy' ? 0.68 : 0.35;
    try {
      window.chrome?.webview?.postMessage({ type: 'RBC_SET_TRANSLUCENCY', value: val });
    } catch {
      // The page preference remains available if the host is closing.
    }
  }, [glassPreset]);

  useEffect(() => {
    document.documentElement.dataset.rbcCompact = compactMode ? '1' : '0';
    try { window.localStorage.setItem('rbc-compact', compactMode ? '1' : '0'); } catch { /* ignore */ }
  }, [compactMode]);

  useEffect(() => {
    document.documentElement.dataset.rbcAccent = accentTheme;
    try { window.localStorage.setItem('rbc-accent-theme', accentTheme); } catch { /* ignore */ }
  }, [accentTheme]);

  return { compactMode, setCompactMode, accentTheme, setAccentTheme, glassPreset, cycleGlassPreset };
}

export function ConsoleAppearanceProvider({ children }: { children: ReactNode }) {
  const appearance = useAppearanceState();
  return createElement(AppearanceContext.Provider, { value: appearance }, children);
}

export function useConsoleAppearance() {
  const appearance = useContext(AppearanceContext);
  if (!appearance) throw new Error('Console appearance requires its root provider');
  return appearance;
}

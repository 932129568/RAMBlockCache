// RAMBlockCache V11.0 - Native D3D11 Liquid Glass ROI & Pointer Sync Hook
// Replaces CPU Float32Array putImageData wave rendering and dead SVG backdrop filters.
import { useEffect, useRef } from 'react';

export interface NativeGlassCardDescriptor {
  id: string;
  x: number;
  y: number;
  width: number;
  height: number;
  cornerRadius: number;
  bezelWidth: number;
  glassDepth: number;
  profileType: 0 | 1;
  capsuleMergeK: number;
}

export interface NativePolarityState {
  polarity: 'light' | 'dark';
  avgLumaY: number;
  demoVisibleMode: boolean;
}

declare global {
  interface Window {
    chrome?: {
      webview?: {
        postMessage: (message: unknown) => void;
        addEventListener: (type: 'message', listener: (ev: { data: unknown }) => void) => void;
        removeEventListener: (type: 'message', listener: (ev: { data: unknown }) => void) => void;
      };
    };
  }
}

export function useNativeGlassSync(
  containerSelector = '[data-rbc-glass]',
  onPolarityChange?: (state: NativePolarityState) => void
) {
  const rafIdRef = useRef<number | null>(null);
  const lastSigRef = useRef<string>('');

  useEffect(() => {
    if (window.chrome?.webview) {
      document.documentElement.classList.add('rbc-host-transparent');
    }
    const radiusCache = new WeakMap<HTMLElement, number>();

    const postLayout = () => {
      rafIdRef.current = null;
      const dpr = window.devicePixelRatio || 1;
      const nodes = Array.from(document.querySelectorAll<HTMLElement>(containerSelector));
      const cards: NativeGlassCardDescriptor[] = [];

      for (const el of nodes) {
        const rect = el.getBoundingClientRect();
        if (rect.width <= 0 || rect.height <= 0) continue;
        if (rect.bottom < 0 || rect.top > window.innerHeight) continue;

        const tier = el.dataset.rbcGlass || 'regular';
        const isLip = tier === 'lip' || tier === 'nav-pill';
        let radiusCss = radiusCache.get(el);
        if (radiusCss === undefined) {
          const style = window.getComputedStyle(el);
          const parsed = parseFloat(style.borderTopLeftRadius || '18');
          radiusCss = Number.isFinite(parsed) && parsed > 0 ? parsed : 18;
          radiusCache.set(el, radiusCss);
        }

        cards.push({
          id: el.dataset.rbcGlassId || '',
          x: Math.round(rect.left * dpr),
          y: Math.round(rect.top * dpr),
          width: Math.round(rect.width * dpr),
          height: Math.round(rect.height * dpr),
          cornerRadius: radiusCss * dpr,
          bezelWidth: (isLip ? 18 : 24) * dpr,
          glassDepth: (isLip ? 24 : 30) * dpr,
          profileType: isLip ? 1 : 0,
          capsuleMergeK: isLip ? 14 * dpr : 0,
        });
      }

      const capped = cards.slice(0, 32);
      const sig = `${dpr}:${capped.map((c) => `${c.id},${c.x},${c.y},${c.width},${c.height},${c.profileType}`).join(';')}`;
      if (sig === lastSigRef.current) return;
      lastSigRef.current = sig;

      window.chrome?.webview?.postMessage({
        type: 'RBC_GLASS_ROI_SYNC',
        dpr,
        cards: capped,
      });
    };

    const scheduleSync = () => {
      if (rafIdRef.current === null) {
        rafIdRef.current = window.requestAnimationFrame(postLayout);
      }
    };

    const resizeObserver = new ResizeObserver(scheduleSync);
    resizeObserver.observe(document.body);
    const mutObserver = new MutationObserver(scheduleSync);
    mutObserver.observe(document.body, { childList: true, subtree: true });
    window.addEventListener('scroll', scheduleSync, { passive: true, capture: true });
    window.addEventListener('resize', scheduleSync, { passive: true });

    const handleHostMessage = (ev: { data: unknown }) => {
      const msg = ev.data as { type?: string; payload?: NativePolarityState } | null;
      if (msg?.type === 'RBC_APCA_POLARITY' && msg.payload && onPolarityChange) {
        document.documentElement.dataset.rbcPolarity = msg.payload.polarity;
        onPolarityChange(msg.payload);
      }
    };

    window.chrome?.webview?.addEventListener('message', handleHostMessage);
    scheduleSync();

    return () => {
      if (rafIdRef.current !== null) window.cancelAnimationFrame(rafIdRef.current);
      resizeObserver.disconnect();
      mutObserver.disconnect();
      window.removeEventListener('scroll', scheduleSync, true);
      window.removeEventListener('resize', scheduleSync);
      window.chrome?.webview?.removeEventListener('message', handleHostMessage);
    };
  }, [containerSelector, onPolarityChange]);
}

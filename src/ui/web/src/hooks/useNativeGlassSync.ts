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

  useEffect(() => {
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
        const style = window.getComputedStyle(el);
        const radiusCss = parseFloat(style.borderTopLeftRadius || '18') || 18;

        cards.push({
          id: el.dataset.rbcGlassId || '',
          x: rect.left * dpr,
          y: rect.top * dpr,
          width: rect.width * dpr,
          height: rect.height * dpr,
          cornerRadius: radiusCss * dpr,
          bezelWidth: (isLip ? 18 : 24) * dpr,
          glassDepth: (isLip ? 24 : 30) * dpr,
          profileType: isLip ? 1 : 0,
          capsuleMergeK: isLip ? 14 * dpr : 0,
        });
      }

      window.chrome?.webview?.postMessage({
        type: 'RBC_GLASS_ROI_SYNC',
        dpr,
        cards: cards.slice(0, 32),
      });
    };

    const scheduleSync = () => {
      if (rafIdRef.current === null) {
        rafIdRef.current = window.requestAnimationFrame(postLayout);
      }
    };

    const resizeObserver = new ResizeObserver(scheduleSync);
    resizeObserver.observe(document.body);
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
      window.removeEventListener('scroll', scheduleSync, true);
      window.removeEventListener('resize', scheduleSync);
      window.chrome?.webview?.removeEventListener('message', handleHostMessage);
    };
  }, [containerSelector, onPolarityChange]);
}

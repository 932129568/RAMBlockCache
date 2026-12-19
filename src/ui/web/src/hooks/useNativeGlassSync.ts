// RAMBlockCache V11.0 - Native D3D11 Liquid Glass ROI & Pointer Sync Hook
// Replaces CPU Float32Array putImageData wave rendering and dead SVG backdrop filters.
import { useEffect } from 'react';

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
  useEffect(() => {
    const webview = window.chrome?.webview;
    if (!webview) return;

    document.documentElement.classList.add('rbc-host-transparent');
    let rafId: number | null = null;
    let lastSig = '';
    let radiusCache = new WeakMap<HTMLElement, number>();
    let targetsChanged = true;
    let targets = new Set<HTMLElement>();

    const postLayout = () => {
      rafId = null;
      const dpr = window.devicePixelRatio || 1;
      if (targetsChanged) {
        const next = new Set(document.querySelectorAll<HTMLElement>(containerSelector));
        for (const el of targets) {
          if (!next.has(el)) resizeObserver.unobserve(el);
        }
        for (const el of next) {
          if (!targets.has(el)) resizeObserver.observe(el);
        }
        targets = next;
        targetsChanged = false;
      }
      const cards: NativeGlassCardDescriptor[] = [];

      for (const el of targets) {
        const rect = el.getBoundingClientRect();
        if (rect.width <= 0 || rect.height <= 0) continue;
        if (rect.bottom <= 0 || rect.top >= window.innerHeight ||
            rect.right <= 0 || rect.left >= window.innerWidth) continue;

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
        if (cards.length === 32) break;
      }

      const sig = JSON.stringify([dpr, cards]);
      if (sig === lastSig) return;
      lastSig = sig;

      webview.postMessage({
        type: 'RBC_GLASS_ROI_SYNC',
        dpr,
        cards,
      });
    };

    const scheduleSync = () => {
      if (rafId === null) {
        rafId = window.requestAnimationFrame(postLayout);
      }
    };

    const invalidateStyles = () => {
      radiusCache = new WeakMap<HTMLElement, number>();
      scheduleSync();
    };
    const resizeObserver = new ResizeObserver(invalidateStyles);
    resizeObserver.observe(document.body);
    const mightChangeTargets = (node: Node) => {
      if (!(node instanceof Element)) return false;
      if (node.matches(containerSelector) || node.querySelector(containerSelector)) return true;
      for (const target of targets) {
        if (node.contains(target)) return true;
      }
      return false;
    };
    const mutObserver = new MutationObserver((records) => {
      for (const record of records) {
        const affectsTargets = record.type === 'attributes'
          ? mightChangeTargets(record.target)
          : [...record.addedNodes, ...record.removedNodes].some(mightChangeTargets);
        if (affectsTargets) {
          targetsChanged = true;
          invalidateStyles();
          return;
        }
      }
      scheduleSync();
    });
    mutObserver.observe(document.body, {
      childList: true, subtree: true, attributes: true,
      attributeFilter: ['class', 'data-rbc-glass', 'data-rbc-glass-id', 'data-rbc-native-glass'],
    });
    window.addEventListener('scroll', scheduleSync, { passive: true, capture: true });
    window.addEventListener('resize', invalidateStyles, { passive: true });

    // Transforms can move a card or its ancestor without changing its layout size.
    // Only remeasure once the motion settles, even if several cards finish together.
    const onMotionSettled = (event: AnimationEvent | TransitionEvent) => {
      if (event.pseudoElement || !(event.target instanceof HTMLElement)) return;
      if ('propertyName' in event) {
        if (!['transform', 'translate', 'scale', 'rotate'].includes(event.propertyName)) return;
      } else if (!['rbc-fade-up', 'rbc-console-enter', 'rbc-pop-in', 'rbc-pop-out'].includes(event.animationName)) {
        return;
      }
      if (targets.has(event.target) || event.target.querySelector(containerSelector)) scheduleSync();
    };
    const motionEvents = ['animationend', 'animationcancel', 'transitionend', 'transitioncancel'] as const;
    for (const type of motionEvents) document.body.addEventListener(type, onMotionSettled, true);

    let nativePolarityActive = false;
    const handleHostMessage = (ev: { data: unknown }) => {
      const msg = ev.data as { type?: string; payload?: NativePolarityState } | null;
      const payload = msg?.payload;
      if (msg?.type !== 'RBC_APCA_POLARITY' || !payload) return;
      if (payload.polarity !== 'dark' && payload.polarity !== 'light') return;
      if (!Number.isFinite(payload.avgLumaY) || typeof payload.demoVisibleMode !== 'boolean') return;

      const root = document.documentElement;
      nativePolarityActive = true;
      root.classList.replace('rbc-host-transparent', 'rbc-host-dcomp');
      root.dataset.rbcPolarity = payload.polarity;
      root.dataset.rbcApcaPolarity = payload.polarity === 'dark' ? 'light-text' : 'dark-text';
      onPolarityChange?.(payload);
    };

    webview.addEventListener('message', handleHostMessage);
    scheduleSync();

    return () => {
      if (rafId !== null) window.cancelAnimationFrame(rafId);
      resizeObserver.disconnect();
      mutObserver.disconnect();
      window.removeEventListener('scroll', scheduleSync, true);
      window.removeEventListener('resize', invalidateStyles);
      for (const type of motionEvents) document.body.removeEventListener(type, onMotionSettled, true);
      webview.removeEventListener('message', handleHostMessage);
      if (nativePolarityActive) {
        const root = document.documentElement;
        root.classList.remove('rbc-host-dcomp');
        delete root.dataset.rbcPolarity;
        delete root.dataset.rbcApcaPolarity;
      }
    };
  }, [containerSelector, onPolarityChange]);
}

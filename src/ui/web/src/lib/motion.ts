import { useEffect, useRef, useState, useSyncExternalStore } from 'react';

const REDUCED_MOTION = '(prefers-reduced-motion: reduce)';
const NUMBER_DURATION_MS = 240;

// WebView2 may delay a frame past the next stats poll. Share one deadline timer
// across active numbers and let normal frames finish before the fallback fires.
const deadlines = new Map<() => void, number>();
let deadlineTimer: number | undefined;

function scheduleDeadline() {
  if (!deadlines.size || deadlineTimer !== undefined) return;
  const delay = Math.min(...deadlines.values()) - performance.now();
  deadlineTimer = window.setTimeout(() => {
    deadlineTimer = undefined;
    const now = performance.now();
    for (const [finish, deadline] of deadlines) {
      if (deadline <= now) finish();
    }
    scheduleDeadline();
  }, Math.max(1, Math.ceil(delay)));
}

function settleNumbers() {
  for (const finish of deadlines.keys()) finish();
}

function reducedMotion() {
  return typeof window.matchMedia === 'function' && window.matchMedia(REDUCED_MOTION).matches;
}

function subscribeReducedMotion(notify: () => void) {
  const media = window.matchMedia?.(REDUCED_MOTION);
  media?.addEventListener?.('change', notify);
  return () => media?.removeEventListener?.('change', notify);
}

export function useReducedMotion() {
  return useSyncExternalStore(subscribeReducedMotion, reducedMotion, () => false);
}

export function useAnimatedNumber(target: number) {
  const reduced = useReducedMotion();
  const [display, setDisplay] = useState(target);
  const lastFrame = useRef(target);

  useEffect(() => {
    const startValue = lastFrame.current;
    if (Object.is(startValue, target)) return;
    if (reduced || document.hidden || !Number.isFinite(startValue) || !Number.isFinite(target)) {
      lastFrame.current = target;
      setDisplay(target);
      return;
    }

    const start = performance.now();
    let frameId = 0;
    const cancel = () => {
      if (!deadlines.delete(finish)) return;
      cancelAnimationFrame(frameId);
      if (!deadlines.size) {
        window.clearTimeout(deadlineTimer);
        deadlineTimer = undefined;
        document.removeEventListener('visibilitychange', settleNumbers);
      }
    };
    const finish = () => {
      cancel();
      lastFrame.current = target;
      setDisplay(target);
    };
    const tick = (now: number) => {
      if (!deadlines.has(finish)) return;
      const progress = Math.min(1, Math.max(0, (now - start) / NUMBER_DURATION_MS));
      if (progress === 1) return finish();
      const weight = 1 - (1 - progress) ** 3;
      const value = startValue + (target - startValue) * weight;
      lastFrame.current = value;
      setDisplay(value);
      frameId = requestAnimationFrame(tick);
    };
    if (!deadlines.size) document.addEventListener('visibilitychange', settleNumbers);
    deadlines.set(finish, start + NUMBER_DURATION_MS + 32);
    scheduleDeadline();
    frameId = requestAnimationFrame(tick);
    return cancel;
  }, [reduced, target]);

  return reduced ? target : display;
}

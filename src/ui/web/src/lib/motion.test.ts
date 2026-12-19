// @vitest-environment jsdom
import { act, cleanup, renderHook } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import { useAnimatedNumber } from './motion';

afterEach(() => {
  cleanup();
  vi.useRealTimers();
  vi.unstubAllGlobals();
});

function setPreference(matches: boolean) {
  const query = new EventTarget() as EventTarget & { matches: boolean };
  query.matches = matches;
  vi.stubGlobal('matchMedia', () => query);
  return query;
}

it('retargets numeric transitions from the last displayed value', () => {
  setPreference(false);
  vi.useFakeTimers({ toFake: ['requestAnimationFrame', 'cancelAnimationFrame', 'performance'] });
  const { result, rerender } = renderHook(({ value }) => useAnimatedNumber(value), { initialProps: { value: 0 } });
  rerender({ value: 100 });
  act(() => vi.advanceTimersByTime(80));
  const midway = result.current;
  expect(midway).toBeGreaterThan(0);
  expect(midway).toBeLessThan(100);
  rerender({ value: 20 });
  expect(result.current).toBe(midway);
  act(() => vi.advanceTimersByTime(300));
  expect(result.current).toBe(20);
});

it('publishes the exact target when the system enables reduced motion', () => {
  const query = setPreference(false);
  vi.useFakeTimers({ toFake: ['requestAnimationFrame', 'cancelAnimationFrame', 'performance'] });
  const { result, rerender } = renderHook(({ value }) => useAnimatedNumber(value), { initialProps: { value: 10 } });
  rerender({ value: 45 });
  act(() => {
    query.matches = true;
    query.dispatchEvent(new Event('change'));
  });
  expect(result.current).toBe(45);
  expect(vi.getTimerCount()).toBe(0);
});

it('shares one fallback and settles the newest values even when no frames arrive', () => {
  setPreference(false);
  vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout', 'performance'] });
  const frames: FrameRequestCallback[] = [];
  vi.stubGlobal('requestAnimationFrame', (tick: FrameRequestCallback) => frames.push(tick));
  vi.stubGlobal('cancelAnimationFrame', vi.fn());
  const { result, rerender, unmount } = renderHook(({ value }) =>
    [useAnimatedNumber(value), useAnimatedNumber(value * 2)], { initialProps: { value: 0 } });
  expect(vi.getTimerCount()).toBe(0);
  rerender({ value: 10 });
  expect(vi.getTimerCount()).toBe(1);
  act(() => vi.advanceTimersByTime(80));
  rerender({ value: 20 });
  act(() => vi.advanceTimersByTime(300));
  expect(result.current).toEqual([20, 40]);
  expect(vi.getTimerCount()).toBe(0);
  act(() => frames[0]?.(performance.now()));
  expect(result.current).toEqual([20, 40]);
  rerender({ value: 30 });
  unmount();
  expect(vi.getTimerCount()).toBe(0);
});

it('finishes pending transitions on visibility change and releases the timer', () => {
  setPreference(false);
  vi.useFakeTimers();
  const { result, rerender } = renderHook(({ value }) => useAnimatedNumber(value), { initialProps: { value: 0 } });
  rerender({ value: 8 });
  act(() => { document.dispatchEvent(new Event('visibilitychange')); });
  expect(result.current).toBe(8);
  expect(vi.getTimerCount()).toBe(0);
  rerender({ value: 15 });
  act(() => vi.advanceTimersByTime(250));
  expect(result.current).toBe(15);
  expect(vi.getTimerCount()).toBe(0);
});

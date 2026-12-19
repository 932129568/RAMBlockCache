// @vitest-environment jsdom
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { cleanup, renderHook } from '@testing-library/react';
import { createElement, StrictMode, type PropsWithChildren } from 'react';
import { useNativeGlassSync, type NativePolarityState } from './useNativeGlassSync';

interface MockWebViewHost {
  postMessage: ReturnType<typeof vi.fn>;
  addEventListener: ReturnType<typeof vi.fn>;
  removeEventListener: ReturnType<typeof vi.fn>;
  emit: (type: string, payload: unknown) => void;
  posted: () => unknown[];
}

function mountHost(): MockWebViewHost {
  const listeners = new Map<string, Array<(ev: MessageEvent) => void>>();
  const posted: unknown[] = [];
  const host: MockWebViewHost = {
    postMessage: vi.fn((msg: unknown) => {
      posted.push(msg);
    }),
    addEventListener: vi.fn((type: string, fn: (ev: MessageEvent) => void) => {
      const list = listeners.get(type) ?? [];
      list.push(fn);
      listeners.set(type, list);
    }),
    removeEventListener: vi.fn(),
    emit: (type, payload) => {
      for (const fn of listeners.get(type) ?? []) {
        fn({ data: payload } as MessageEvent);
      }
    },
    posted: () => posted,
  };
  Object.defineProperty(window, 'chrome', {
    value: { webview: host },
    configurable: true,
    writable: true,
  });
  return host;
}

function unmountHost(): void {
  delete (window as unknown as { chrome?: unknown }).chrome;
}

class ResizeObserverStub {
  observe(): void {}
  unobserve(): void {}
  disconnect(): void {}
}

describe('useNativeGlassSync V11 行为', () => {
  beforeEach(() => {
    vi.useFakeTimers();
    (globalThis as unknown as { ResizeObserver: unknown }).ResizeObserver = ResizeObserverStub;
    document.body.innerHTML = '';
  });

  afterEach(() => {
    cleanup();
    vi.useRealTimers();
    unmountHost();
    document.body.innerHTML = '';
    delete document.documentElement.dataset.rbcPolarity;
  });

  it('没有 chrome.webview 时安全降级不抛错', () => {
    const scan = vi.spyOn(document, 'querySelectorAll');
    try {
      renderHook(() => useNativeGlassSync('[data-rbc-glass]'));
      window.dispatchEvent(new Event('scroll'));
      window.dispatchEvent(new Event('resize'));
      vi.runAllTimers();
      expect(scan).not.toHaveBeenCalledWith('[data-rbc-glass]');
    } finally {
      scan.mockRestore();
    }
  });

  it('首帧取消后重新挂载仍会发送布局', () => {
    const host = mountHost();
    const wrapper = ({ children }: PropsWithChildren) => createElement(StrictMode, null, children);
    renderHook(() => useNativeGlassSync(), { wrapper });
    vi.runAllTimers();
    expect(host.postMessage).toHaveBeenCalledExactlyOnceWith({
      type: 'RBC_GLASS_ROI_SYNC', dpr: window.devicePixelRatio || 1, cards: [],
    });
  });

  it('向宿主同步 RBC_GLASS_ROI_SYNC 并处理 RBC_APCA_POLARITY 极性消息', () => {
    const host = mountHost();
    const card = document.createElement('div');
    card.dataset.rbcGlass = 'regular';
    card.dataset.rbcGlassId = 'test-card';
    card.getBoundingClientRect = () => ({
      left: 10,
      top: 20,
      width: 200,
      height: 100,
      right: 210,
      bottom: 120,
      x: 10,
      y: 20,
      toJSON: () => ({}),
    });
    document.body.appendChild(card);

    const onPolarity = vi.fn<(s: NativePolarityState) => void>();
    renderHook(() => useNativeGlassSync('[data-rbc-glass]', onPolarity));

    vi.runAllTimers();
    expect(host.postMessage).toHaveBeenCalled();
    const lastMsg = host.posted()[host.posted().length - 1] as { type?: string; cards?: unknown[] };
    expect(lastMsg.type).toBe('RBC_GLASS_ROI_SYNC');
    expect(lastMsg.cards?.length).toBe(1);

    host.emit('message', {
      type: 'RBC_APCA_POLARITY',
      payload: { polarity: 'dark', avgLumaY: 0.18, demoVisibleMode: false },
    });
    expect(document.documentElement.dataset.rbcPolarity).toBe('dark');
    expect(onPolarity).toHaveBeenCalledWith({
      polarity: 'dark',
      avgLumaY: 0.18,
      demoVisibleMode: false,
    });
  });

  it('reuses the target list on scroll and stops measuring after 32 visible cards', async () => {
    const host = mountHost();
    const measure = vi.fn(() => ({
      left: 10, top: 20, width: 180, height: 40, right: 190, bottom: 60,
      x: 10, y: 20, toJSON: () => ({}),
    }));
    for (let i = 0; i < 48; i++) {
      const card = document.createElement('div');
      card.dataset.rbcGlass = 'regular';
      card.dataset.rbcGlassId = String(i);
      card.getBoundingClientRect = measure;
      document.body.appendChild(card);
    }
    const scan = vi.spyOn(document, 'querySelectorAll');
    try {
      renderHook(() => useNativeGlassSync());
      vi.runAllTimers();
      expect(measure).toHaveBeenCalledTimes(32);
      window.dispatchEvent(new Event('scroll'));
      vi.runAllTimers();
      expect(measure).toHaveBeenCalledTimes(64);
      expect(scan).toHaveBeenCalledExactlyOnceWith('[data-rbc-glass]');

      const unrelated = document.createElement('div');
      unrelated.className = 'chart';
      document.body.appendChild(unrelated);
      await Promise.resolve();
      vi.runAllTimers();
      unrelated.classList.add('rendered');
      await Promise.resolve();
      vi.runAllTimers();
      expect(scan).toHaveBeenCalledExactlyOnceWith('[data-rbc-glass]');

      const card = document.body.firstElementChild as HTMLElement;
      card.classList.add('rounded');
      card.style.borderTopLeftRadius = '25px';
      await Promise.resolve();
      vi.runAllTimers();
      expect(host.posted().at(-1)).toMatchObject({
        cards: [{ id: '0', cornerRadius: 25 }, ...Array.from({ length: 31 }, () => expect.any(Object))],
      });
    } finally {
      scan.mockRestore();
    }
  });

  it('realigns cards after their own or an ancestor’s transform without a resize', () => {
    const host = mountHost();
    const parent = document.createElement('section');
    const card = document.createElement('div');
    const button = document.createElement('button');
    card.dataset.rbcGlass = 'regular';
    card.append(button);
    parent.append(card);
    document.body.append(parent);
    let top = 20;
    const measure = vi.fn(() => ({
      left: 4, top, width: 80, height: 40, right: 84, bottom: top + 40,
      x: 4, y: top, toJSON: () => ({}),
    }));
    card.getBoundingClientRect = measure;
    const { unmount } = renderHook(() => useNativeGlassSync());
    vi.runAllTimers();
    expect(host.posted().at(-1)).toMatchObject({ cards: [{ y: 20 }] });

    const emit = (node: HTMLElement, type: string, props: object) =>
      node.dispatchEvent(Object.assign(new Event(type, { bubbles: true }), props));
    emit(button, 'transitionend', { propertyName: 'transform' });
    emit(card, 'transitionend', { propertyName: 'opacity' });
    emit(card, 'animationend', { animationName: 'rbc-pulse' });
    emit(card, 'animationend', { animationName: 'rbc-fade-up', pseudoElement: '::before' });
    vi.runAllTimers();
    expect(measure).toHaveBeenCalledTimes(1);

    top = 12;
    emit(parent, 'animationend', { animationName: 'rbc-console-enter' });
    emit(parent, 'animationcancel', { animationName: 'rbc-fade-up' });
    vi.runAllTimers();
    expect(measure).toHaveBeenCalledTimes(2);
    expect(host.posted().at(-1)).toMatchObject({ cards: [{ y: 12 }] });
    top = 10;
    emit(card, 'transitioncancel', { propertyName: 'transform' });
    vi.runAllTimers();
    expect(host.posted().at(-1)).toMatchObject({ cards: [{ y: 10 }] });
    emit(card, 'transitionend', { propertyName: 'transform' });
    vi.runAllTimers();
    expect(host.postMessage).toHaveBeenCalledTimes(3);
    unmount();
    top = 22;
    emit(parent, 'animationend', { animationName: 'rbc-console-enter' });
    vi.runAllTimers();
    expect(measure).toHaveBeenCalledTimes(4);
  });

  it('applies and clears verified native polarity without a callback', () => {
    const host = mountHost();
    const root = document.documentElement;
    const { unmount } = renderHook(() => useNativeGlassSync());

    host.emit('message', { type: 'RBC_APCA_POLARITY', payload: { polarity: 'invalid' } });
    expect(root.classList.contains('rbc-host-dcomp')).toBe(false);
    for (const [polarity, expected] of [['dark', 'light-text'], ['light', 'dark-text']]) {
      host.emit('message', {
        type: 'RBC_APCA_POLARITY', payload: { polarity, avgLumaY: 0.4, demoVisibleMode: false },
      });
      expect(root.classList.contains('rbc-host-dcomp')).toBe(true);
      expect(root.dataset.rbcApcaPolarity).toBe(expected);
    }
    unmount();
    expect(root.classList.contains('rbc-host-dcomp')).toBe(false);
    expect(root.dataset.rbcApcaPolarity).toBeUndefined();
  });
});

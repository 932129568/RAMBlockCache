// src/ui/web/src/hooks/useNativeGlassSync.test.ts
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { renderHook } from '@testing-library/react';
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
    vi.useRealTimers();
    unmountHost();
    document.body.innerHTML = '';
    delete document.documentElement.dataset.rbcPolarity;
  });

  it('没有 chrome.webview 时安全降级不抛错', () => {
    expect(() => renderHook(() => useNativeGlassSync('[data-rbc-glass]'))).not.toThrow();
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
});
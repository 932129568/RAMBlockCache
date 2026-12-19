// @vitest-environment jsdom
import { cleanup, render, screen } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import renderPageError from './ConsoleError';

const retryKey = 'rbc.staleChunkRetryAt';
const staleChunk = new Error('Failed to fetch dynamically imported module');

afterEach(() => {
  cleanup();
  vi.restoreAllMocks();
  window.sessionStorage.removeItem(retryKey);
});

it('offers a manual reload when an automatic attempt already ran', () => {
  window.sessionStorage.setItem(retryKey, String(Date.now()));
  const save = vi.spyOn(Storage.prototype, 'setItem');

  render(renderPageError({ error: staleChunk, resetErrorBoundary: vi.fn() }));

  expect(save).not.toHaveBeenCalled();
  expect(screen.getByRole('button', { name: '重新加载控制台' })).toBeTruthy();
});

it('offers a manual reload when the retry cannot be recorded', () => {
  vi.spyOn(Storage.prototype, 'setItem').mockImplementation(() => {
    throw new DOMException('Storage unavailable', 'SecurityError');
  });

  render(renderPageError({ error: staleChunk, resetErrorBoundary: vi.fn() }));

  expect(screen.getByRole('alert').textContent).toContain('控制台资源加载失败');
  expect(screen.getByRole('button', { name: '重新加载控制台' })).toBeTruthy();
});

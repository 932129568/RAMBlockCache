// @vitest-environment jsdom
import { cleanup, render, screen } from '@testing-library/react';
import { ErrorBoundary } from 'react-error-boundary';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { lazyOverlay } from './lazy-overlay';
import { loadLegacyPage, loadedLegacyPage, preloadLegacyPage, preloadOtherLegacyPages } from './legacy-pages';

vi.mock('@features/status/StatusPage', () => ({ default: () => <span>status-page</span> }));
vi.mock('@features/volumes/VolumesPage', () => ({ default: () => <span>volumes-page</span> }));
vi.mock('@features/benefit/BenefitPage', () => ({ default: () => <span>benefit-page</span> }));
vi.mock('@features/diagnostics/DiagnosticsPage', () => ({ default: () => <span>diagnostics-page</span> }));
vi.mock('@features/emergency/EmergencyPage', () => ({ default: () => <span>emergency-page</span> }));
vi.mock('@features/settings/SettingsPage', () => ({ default: () => <span>settings-page</span> }));

afterEach(() => {
  cleanup();
  vi.restoreAllMocks();
});

describe('lazyOverlay', () => {
  it('renders nothing while loading, then the component with props, and reuses the module', async () => {
    const load = vi.fn(async () => ({
      default: ({ label }: { label: string }) => <span>{label}</span>,
    }));
    const Overlay = lazyOverlay(load);
    const { container } = render(<Overlay label="first-open" />);
    expect(container.textContent).toBe('');
    expect(await screen.findByText('first-open')).toBeTruthy();
    expect(load).toHaveBeenCalledTimes(1);

    cleanup();
    render(<Overlay label="second-open" />);
    expect(screen.getByText('second-open')).toBeTruthy();
    expect(load).toHaveBeenCalledTimes(1);
  });

  it('throws load failures into the error boundary and retries on the next mount', async () => {
    let fail = true;
    const load = vi.fn(async () => {
      if (fail) throw new Error('chunk failed');
      return { default: () => <span>recovered</span> };
    });
    const Overlay = lazyOverlay(load);
    const consoleError = vi.spyOn(console, 'error').mockImplementation(() => {});
    const first = render(
      <ErrorBoundary fallback={<span>fallback</span>}><Overlay /></ErrorBoundary>,
    );
    expect(await screen.findByText('fallback')).toBeTruthy();
    first.unmount();
    consoleError.mockRestore();

    fail = false;
    render(<ErrorBoundary fallback={<span>fallback</span>}><Overlay /></ErrorBoundary>);
    expect(await screen.findByText('recovered')).toBeTruthy();
  });
});

describe('legacy page loader', () => {
  it('resolves a route component, caches it, and exposes it for instant revisits', async () => {
    const status = await loadLegacyPage('/status');
    expect(typeof status).toBe('function');
    expect(loadedLegacyPage('status')).toBe(status);
    expect(loadedLegacyPage('/STATUS/')).toBe(status);
    expect(await loadLegacyPage('status')).toBe(status);
    expect(await loadLegacyPage('volumes')).not.toBe(status);
    expect(loadedLegacyPage('volumes')).toBe(await loadLegacyPage('volumes'));
  });

  it('maps unknown segments to the status page and preloads quietly', async () => {
    const status = await loadLegacyPage('status');
    expect(loadedLegacyPage('does-not-exist')).toBe(status);
    expect(await loadLegacyPage('does-not-exist')).toBe(status);
    expect(() => preloadLegacyPage('/benefit')).not.toThrow();
    expect(await loadLegacyPage('benefit')).toBe(loadedLegacyPage('benefit'));
  });

  it('warms every remaining route in the background', async () => {
    preloadOtherLegacyPages('/status');
    for (const route of ['status', 'volumes', 'benefit', 'diagnostics', 'emergency', 'settings']) {
      const component = await loadLegacyPage(route);
      expect(loadedLegacyPage(route)).toBe(component);
    }
  });
});

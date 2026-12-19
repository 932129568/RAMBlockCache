// @vitest-environment jsdom
import { cleanup, render, screen } from '@testing-library/react';
import { afterEach, expect, it } from 'vitest';
import { decodeV12Status } from '@protocol/v12-status';
import V12Status from './V12Status';

afterEach(cleanup);

const sample = {
  state: 'available', driverVersion: '12.0.0.11', cacheBudgetMb: 2048, blockBytes: 4096,
  readEnabled: true, writeBackEnabled: false, l2Enabled: false,
  eligibleReadRequests: '0', readHits: '0', readHitBytes: '0', cacheBytes: '0',
} as const;
const admission = {
  openAdmitted: '9', openOptions: '1', openSections: '18446744073709551615',
  readFlags: '10', readRange: '11', readContext: '12', readStream: '13', readBuffer: '14',
};

it('shows V13 image and data section counters independently', () => {
  const status = decodeV12Status({ ...sample, driverVersion: '13.0.0.2',
    admission: { ...admission, openImageSection: '24', openDataSection: '23', readNoFullBlock: '21' } });
  if (status.state !== 'available') throw Error(status.state);
  render(<V12Status status={status} stale={false} />);
  expect(screen.getByText('V13 状态')).toBeDefined();
  expect(screen.getByText('已有映像映射').nextElementSibling?.textContent).toBe('24');
  expect(screen.getByText('已有数据映射').nextElementSibling?.textContent).toBe('23');
  expect(screen.getByText('未覆盖完整缓存块').nextElementSibling?.textContent).toBe('21');
  expect(screen.queryByText('缺少映射信息')).toBeNull();
});

it('keeps file and read counters separate, with a full package revision', () => {
  const status = decodeV12Status({ ...sample, admission });
  if (status.state !== 'available') throw Error(status.state);
  render(<V12Status status={status} stale />);
  expect(screen.getByText('驱动 12.0.0.11')).toBeDefined();
  expect(screen.getByText('尚无已准入的读请求')).toBeDefined();
  expect(screen.getByText('映射状态不符').nextElementSibling?.textContent).toBe('18,446,744,073,709,551,615');
  expect(screen.getByText('缓冲区不可用').nextElementSibling?.textContent).toBe('14');
  expect(screen.getByRole('status').textContent).toContain('上一次结果');
});

it.each([undefined, null, [], {}, { ...admission, readFlags: 0 }, { ...admission, readRange: '-1' },
  { ...admission, openOptions: '18446744073709551616' }])('isolates missing or invalid diagnostics %#', value => {
  expect(decodeV12Status({ ...sample, admission: value })).toEqual(sample);
});

it('distinguishes a legacy core build and an admitted read with no hit', () => {
  render(<V12Status status={{ ...sample, driverVersion: '10.4.1', eligibleReadRequests: '3' }} stale={false} />);
  expect(screen.getByText('核心版本 10.4.1 · 驱动包版本未提供')).toBeDefined();
  expect(screen.getByText('已准入的读取尚未命中 L1')).toBeDefined();
  expect(screen.queryByText('准入诊断')).toBeNull();
});

it('reports running V12 without telemetry without inventing zero counters', () => {
  render(<V12Status status={{ state: 'unavailable', reason: 'port_not_found', code: '0x80070002' }} stale={false} />);
  expect(screen.getByRole('status').textContent).toContain('遥测端口未启用');
  expect(screen.queryByText('L1 命中')).toBe(null);
});

it('renders exact 64-bit counters and distinguishes stale telemetry', () => {
  render(<V12Status status={{ state: 'available', driverVersion: '12.0.0', cacheBudgetMb: 2048,
    blockBytes: 4096, readEnabled: true, writeBackEnabled: false, l2Enabled: false,
    eligibleReadRequests: '64', readHits: '56', readHitBytes: '18446744073709551615', cacheBytes: '0' }} stale />);
  expect(screen.getByText('18,446,744,073,709,551,615')).toBeDefined();
  expect(screen.getByRole('status').textContent).toContain('上一次结果');
});

it.each([
  { eligibleReadRequests: '64', readHits: '56', rate: '87.5%', showMeter: true },
  { eligibleReadRequests: '3000', readHits: '1', rate: '<0.1%', showMeter: true },
  { eligibleReadRequests: '3000', readHits: '2999', rate: '>99.9%', showMeter: true },
  { eligibleReadRequests: '3000', readHits: '3000', rate: '100.0%', showMeter: true },
  { eligibleReadRequests: '0', readHits: '0', rate: '—', showMeter: false },
  { eligibleReadRequests: '10', readHits: '11', rate: '—', showMeter: false },
])('shows a hit ratio only for a coherent sample', ({ eligibleReadRequests, readHits, rate, showMeter }) => {
  render(<V12Status status={{ state: 'available', driverVersion: '12.0.0', cacheBudgetMb: 2048,
    blockBytes: 4096, readEnabled: true, writeBackEnabled: false, l2Enabled: false,
    eligibleReadRequests, readHits, readHitBytes: '0', cacheBytes: '0' }} stale={false} />);
  expect(screen.getByText(rate)).toBeDefined();
  expect(screen.queryByRole('meter', { name: 'L1 命中率' }) !== null).toBe(showMeter);
});

it('marks an unavailable cached status as stale after a background error', () => {
  render(<V12Status status={{ state: 'unavailable', reason: 'port_not_found', code: '0x80070002' }} stale />);
  expect(screen.getByRole('status').textContent).toContain('上次结果：驱动正在运行，遥测端口未启用');
  expect(screen.getByRole('status').textContent).not.toMatch(/V1[23]/);
  expect(screen.getByText('未确认')).toBeDefined();
  expect(screen.queryByText('运行中')).toBeNull();
});

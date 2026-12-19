// @vitest-environment jsdom
import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, expect, it } from 'vitest';
import BenefitChart from './BenefitChart';
import { ReadHeatmap } from './benefit-charts';
import { axisPositions, changeSpan, crop, fullSpan, nearestPoint, timeOffsets, trendPaths } from './trend-model';

afterEach(cleanup);

it('preserves isolated readings and breaks both stroke and fill across idle gaps', () => {
  const result = trendPaths([0, 50, null, 0, null, 50, 100], 100);
  expect(result.stroke).toBe('M0,100L166.67,50M833.33,50L1000,0');
  expect(result.fill.match(/Z/g)).toHaveLength(2);
  expect(result.dots).toEqual([{ x: 500, y: 100 }]);
  expect(trendPaths([null, 100], 100).dots).toEqual([{ x: 1000, y: 0 }]);
});

it('spaces short and long samples by elapsed time and snaps to the same points after zoom', () => {
  const offsets = timeOffsets([{ t: 100, intervalMs: null }, { t: 475, intervalMs: 250 },
    { t: 1400, intervalMs: 1000 }, { t: 1900, intervalMs: null }]);
  expect(offsets).toEqual([0, 250, 1250, 1750]);
  const positions = axisPositions(0, 2, offsets);
  expect(positions).toEqual([0, 200, 1000]);
  expect(nearestPoint(positions, 150)).toBe(1);
  expect(nearestPoint(positions, 610)).toBe(2);
  expect(trendPaths([null, 50, 100], 100, positions).stroke).toBe('M200,50L1000,0');
  expect(axisPositions(1, 3, offsets)[1]).toBeCloseTo(666.67, 2);
  expect(axisPositions(2, 2, offsets)).toEqual([500]);
});

it('bounds pan and zoom and roundtrips every slider position', () => {
  expect(changeSpan(fullSpan, .5, .5)).toEqual([.25, .75]);
  expect(changeSpan([.25,.75], 1, .5, 2)).toEqual([.5,1]);
  for (let last = 1; last < 120; ++last) {
    for (let i = 0; i < last; ++i) {
      const [start, end] = crop([i / last, (i + 1) / last], last + 1);
      if (start !== i || end !== i + 1) throw Error('slider rounding changed the interval');
    }
  }
});

it('inspects samples from the keyboard and resets the selected window', () => {
  render(<BenefitChart percent label="命中率" times={['a','b','c','d']} height={200}
    series={[{ label: '命中率', color: 'blue', data: [null, 100, 50, null] }]} />);
  const cursor = screen.getByRole('slider', { name: '命中率采样点' });
  fireEvent.keyDown(cursor, { key: 'ArrowLeft' });
  expect(cursor.getAttribute('aria-valuetext')).toBe('c 命中率 50.0%');
  fireEvent.change(screen.getByLabelText('窗口起点'), { target: { value: '2' } });
  expect(cursor.getAttribute('aria-valuemin')).toBe('2');
  fireEvent.click(screen.getByText('全部'));
  expect(cursor.getAttribute('aria-valuemin')).toBe('0');
});

it('toggles a series and inspects a cold stripe without rounding the source data', () => {
  render(<><BenefitChart label="读速率" times={['a','b']} height={220}
    series={[{ label: '命中读', color: 'blue', data: [1, 2] }, { label: '下盘读', color: 'purple', data: [0, 4] }]} />
    <ReadHeatmap rates={[2,...Array(63).fill(0)]} time="b" /></>);
  const legend = screen.getByRole('button', { name: '命中读' });
  fireEvent.click(legend);
  expect(legend.getAttribute('aria-pressed')).toBe('false');
  expect(screen.getByText('b · 下盘读 4.00 MB/s')).toBeDefined();
  fireEvent.click(legend);
  expect(legend.getAttribute('aria-pressed')).toBe('true');
  const input = screen.getByLabelText('查看分片读速率');
  fireEvent.change(input, { target: { value: '63' } });
  expect(input.getAttribute('aria-valuetext')).toBe('分片 63 · 0.00 MB/s');
});

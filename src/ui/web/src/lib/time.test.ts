import { expect, it } from 'vitest';
import { filetimeToDate, filetimeToFull, filetimeToTime } from './time';

it('formats FILETIME with padded numeric fields in the local timezone', () => {
  const local = new Date(2026, 1, 3, 4, 5, 6, 125);
  const ticks = (local.getTime() + 11644473600000) * 10000;
  expect(filetimeToDate(ticks)?.getTime()).toEqual(local.getTime());
  expect(filetimeToTime(ticks)).toBe('04:05:06');
  expect(filetimeToFull(ticks)).toBe('2026-02-03 04:05:06.125');
});

it.each([0, -1, NaN, Infinity])('uses an empty indicator for invalid FILETIME %s', (ticks) => {
  expect(filetimeToDate(ticks)).toBeNull();
  expect(filetimeToTime(ticks)).toBe('—');
  expect(filetimeToFull(ticks)).toBe('—');
});

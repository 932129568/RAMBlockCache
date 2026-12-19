// The driver sends NT FILETIME in 100 ns units from 1601-01-01.
const FILETIME_EPOCH_DIFF_MS = 11644473600000;

export function filetimeToDate(ticks: number): Date | null {
  if (ticks <= 0) return null;
  const date = new Date(ticks / 10000 - FILETIME_EPOCH_DIFF_MS);
  return Number.isFinite(date.getTime()) ? date : null;
}

function twoDigits(value: number) {
  return String(value).padStart(2, '0');
}

export function localTime(date: Date) {
  return [date.getHours(), date.getMinutes(), date.getSeconds()].map(twoDigits).join(':');
}

export function filetimeToTime(ticks: number): string {
  const date = filetimeToDate(ticks);
  return date ? localTime(date) : '—';
}

export function filetimeToFull(ticks: number): string {
  const date = filetimeToDate(ticks);
  if (!date) return '—';
  const day = [String(date.getFullYear()).padStart(4, '0'), twoDigits(date.getMonth() + 1), twoDigits(date.getDate())];
  return `${day.join('-')} ${localTime(date)}.${String(date.getMilliseconds()).padStart(3, '0')}`;
}

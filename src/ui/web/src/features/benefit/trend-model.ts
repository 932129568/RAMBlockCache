// Normalized SVG coordinates. Separate paths keep idle periods out of the fill.
export type Span = readonly [number, number];
export const fullSpan: Span = [0, 1];

export function changeSpan(span: Span, factor: number, anchor: number, shift = 0): Span {
  const width = span[1] - span[0];
  const next = Math.min(1, Math.max(.01, width * factor));
  const start = Math.max(0, Math.min(1 - next, span[0] + (width - next) * anchor + shift));
  return [start, start + next];
}

export function crop(span: Span, length: number): Span {
  const last = Math.max(0, length - 1);
  // Undo binary rounding when a slider stop is converted back to an index.
  return [Math.floor(span[0] * last + 1e-9), Math.ceil(span[1] * last - 1e-9)];
}

// Spacing follows sampling time. A reset has no interval, so use the gap
// between local receipts there. Relative offsets avoid wall-clock drift.
export function timeOffsets(samples: readonly { t: number; intervalMs: number | null }[]) {
  let offset = 0;
  return samples.map((s, i) => {
    if (i) offset += s.intervalMs ?? Math.max(1, s.t - samples[i - 1]!.t);
    return offset;
  });
}

export function axisPositions(left: number, right: number, offsets?: readonly number[]) {
  const origin = offsets?.[left] ?? left;
  const duration = (offsets?.[right] ?? right) - origin;
  return Array.from({ length: right - left + 1 }, (_, i) =>
    duration > 0 ? ((offsets?.[left + i] ?? left + i) - origin) * 1000 / duration : 500);
}

export function nearestPoint(positions: readonly number[], x: number) {
  let closest = 0;
  for (let i = 1; i < positions.length; i++) {
    if (Math.abs(positions[i]! - x) < Math.abs(positions[closest]! - x)) closest = i;
  }
  return closest;
}

export function trendPaths(values: readonly (number | null)[], ceiling: number,
                           positions = axisPositions(0, values.length - 1)) {
  const dots: { x: number; y: number }[] = [];
  let stroke = '', fill = '', segment = '';
  let start = 0, end = 0, y = 0;
  const finish = () => {
    if (!segment) return;
    if (start === end) dots.push({ x: start, y });
    else {
      stroke += segment;
      fill += segment + `L${end},100H${start}Z`;
    }
    segment = '';
  };
  values.forEach((v, i) => {
    if (v == null || !Number.isFinite(v)) return finish();
    end = Math.round(positions[i]! * 100) / 100;
    y = Math.round(10000 * (1 - v / ceiling)) / 100;
    if (!segment) start = end;
    segment += `${segment ? 'L' : 'M'}${end},${y}`;
  });
  finish();
  return { dots, stroke, fill };
}

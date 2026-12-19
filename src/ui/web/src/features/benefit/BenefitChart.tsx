import { useEffect, useRef, useState, type PointerEvent } from 'react';
import { axisPositions, changeSpan, crop, fullSpan, nearestPoint, trendPaths, type Span } from './trend-model';

type Series = { label: string; data: (number | null)[]; color: string };
type Props = { label: string; times: string[]; offsets?: number[]; series: Series[]; percent?: boolean; height: number };

function useViewport(zoomable: boolean) {
  const frame = useRef<HTMLDivElement>(null);
  const [span, setSpan] = useState<Span>(fullSpan);
  const pointers = useRef(new Map<number, number>());
  useEffect(() => {
    const node = frame.current;
    if (!node || !zoomable) return;
    const wheel = (event: WheelEvent) => {
      if (event.ctrlKey || !event.deltaY) return;
      const box = node.getBoundingClientRect();
      event.preventDefault();
      setSpan(prev => changeSpan(prev, event.deltaY > 0 ? 1.25 : .8, (event.clientX - box.left) / box.width));
    };
    node.addEventListener('wheel', wheel, { passive: false });
    return () => node.removeEventListener('wheel', wheel);
  }, [zoomable]);

  function start(e: PointerEvent<HTMLDivElement>) {
    if (!zoomable || e.button !== 0) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    pointers.current.set(e.pointerId, e.clientX);
  }

  function move(e: PointerEvent<HTMLDivElement>) {
    const previous = pointers.current.get(e.pointerId);
    if (previous === undefined) return;
    const x = e.clientX;
    const width = e.currentTarget.clientWidth;
    const other = [...pointers.current].find(([id]) => id !== e.pointerId)?.[1];
    pointers.current.set(e.pointerId, x);
    if (other === undefined) {
      setSpan(prev => changeSpan(prev, 1, 0, (previous - x) / width * (prev[1] - prev[0])));
    } else if (Math.abs(other - x) > 2) {
      const anchor = (other - e.currentTarget.getBoundingClientRect().left) / width;
      setSpan(prev => changeSpan(prev, Math.abs((other - previous) / (other - x)), anchor));
    }
  }
  return { frame, span, setSpan, start, move, end: (e: PointerEvent) => pointers.current.delete(e.pointerId) };
}

const tick = new Intl.NumberFormat('zh-CN', { maximumSignificantDigits: 3, notation: 'compact' });

export default function BenefitChart({ label, times, offsets, series, percent = false, height }: Props) {
  const [hidden, setHidden] = useState<string | null>(null);
  const [cursor, setCursor] = useState<number | null>(null);
  const { frame, span, setSpan, start, move, end } = useViewport(percent);
  const [left, right] = crop(span, times.length);
  const index = Math.max(left, Math.min(right, cursor ?? right));
  const visible = series.filter(s => s.label !== hidden).map(s => ({ ...s, data: s.data.slice(left, right + 1) }));
  const peak = Math.max(0, ...visible.flatMap(s => s.data.map(n => n ?? 0)));
  const ceiling = percent ? 100 : peak > 0 ? peak * 1.05 : 1;
  const readout = visible.map(s => {
    const value = s.data[index - left];
    return s.label + ' ' + (value == null ? '—' : value.toFixed(percent ? 1 : 2) + (percent ? '%' : ' MB/s'));
  }).join(' · ');
  const positions = axisPositions(left, right, offsets);
  const cursorX = positions[index - left]! / 10;
  return (
    <div className="rbc-series">
      <div className="rbc-series-caption">
        {series.length > 1 && <div>{series.map(s => (
          <button key={s.label} type="button" aria-pressed={s.label !== hidden}
            onClick={() => setHidden(old => old ? null : s.label)}>
            <i style={{ background: s.color }} />{s.label}
          </button>
        ))}</div>}
        <span>{times[index]} · {readout}</span>
      </div>
      <div className="rbc-series-frame" ref={frame} style={{ height: height - 76 }}
        data-zoom={percent} onPointerDown={start} onLostPointerCapture={end}
        onPointerLeave={() => setCursor(null)} onDoubleClick={() => setSpan(fullSpan)}
        onPointerMove={event => {
          move(event);
          const box = event.currentTarget.getBoundingClientRect();
          if (box.width) setCursor(left + nearestPoint(positions, (event.clientX - box.left) * 1000 / box.width));
        }}
        role="slider" tabIndex={0} aria-label={label + '采样点'} aria-valuemin={left}
        aria-valuemax={right} aria-valuenow={index} aria-valuetext={times[index] + ' ' + readout}
        onBlur={() => setCursor(null)}
        onKeyDown={event => {
          switch (event.key) {
            case 'Home': setCursor(left); break;
            case 'End': setCursor(null); break;
            case 'ArrowLeft': case 'ArrowDown': setCursor(Math.max(left, index - 1)); break;
            case 'ArrowRight': case 'ArrowUp': setCursor(Math.min(right, index + 1)); break;
            default: return;
          }
          event.preventDefault();
        }}>
        {[0, .5, 1].map(r => <div key={r} className="rbc-series-grid" style={{ bottom: r * 100 + '%' }}>
          <span>{tick.format(r * ceiling)}{percent && '%'}</span>
        </div>)}
        <div role="img" aria-label={label}>{visible.map(s => {
          const paths = trendPaths(s.data, ceiling, positions);
          return <div key={s.label} className="rbc-series-line" style={{ color: s.color }}>
            <svg viewBox="0 0 1000 100" preserveAspectRatio="none" aria-hidden="true">
              {percent && <path d={paths.fill} fill="var(--rbc-chart-area-fill)" />}
              <path d={paths.stroke} fill="none" stroke="currentColor" strokeWidth="2"
                strokeDasharray={s.label === series[1]?.label ? '6 4' : undefined}
                strokeLinejoin="round" vectorEffect="non-scaling-stroke" />
            </svg>
            {paths.dots.map(p => <i key={p.x} style={{ left: p.x / 10 + '%', top: p.y + '%' }} />)}
          </div>;
        })}</div>
        {cursor !== null && <div className="rbc-series-marker" style={{ left: cursorX + '%' }} />}
      </div>
      <div className="rbc-series-axis"><span>{times[left]}</span><span>{times[right]}</span></div>
      {percent && times.length > 1 && <div className="rbc-series-zoom">
        <span>起点</span>
        <input type="range" aria-label="窗口起点" aria-valuetext={times[left]} min={0} max={times.length - 1}
          value={left} onChange={e => setSpan([Math.min(right - 1, e.target.valueAsNumber) / (times.length - 1), right / (times.length - 1)])} />
        <span>终点</span>
        <input type="range" aria-label="窗口终点" aria-valuetext={times[right]} min={0} max={times.length - 1}
          value={right} onChange={e => setSpan([left / (times.length - 1), Math.max(left + 1, e.target.valueAsNumber) / (times.length - 1)])} />
        <button type="button" onClick={() => setSpan(fullSpan)}>全部</button>
      </div>}
    </div>
  );
}

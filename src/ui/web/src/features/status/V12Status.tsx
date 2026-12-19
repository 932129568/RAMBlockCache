import type { ActiveV12, V12Admission } from '@protocol/v12-status';
import './v12-status.css';

const integer = new Intl.NumberFormat('zh-CN');
const percent = new Intl.NumberFormat('zh-CN', { minimumFractionDigits: 1, maximumFractionDigits: 1 });

function formatHitRate(readHits: string, eligibleReadRequests: string) {
  const requests = BigInt(eligibleReadRequests);
  const hits = BigInt(readHits);
  // Counters can be sampled while the driver is still processing requests.
  if (requests === 0n || hits > requests) return null;
  const rounded = Number((hits * 1000n + requests / 2n) / requests) / 10;
  const text = hits > 0n && rounded === 0 ? '<0.1%' : hits < requests && rounded === 100
    ? '>99.9%' : `${percent.format(rounded)}%`;
  return { value: Number(hits) / Number(requests) * 100, text };
}

function AdmissionPanel({ counters }: { counters: V12Admission }) {
  const groups = [
    { title: '文件打开', rows: [
      ['已准入', counters.openAdmitted],
      ['打开选项不符', counters.openOptions],
      ['映射状态不符', counters.openSections],
      ['缺少映射信息', counters.openMissingSections],
      ['已有数据映射', counters.openDataSection],
      ['已有映像映射', counters.openImageSection],
    ] },
    { title: '读取绕过缓存', rows: [
      ['读取方式不符', counters.readFlags],
      ['读取范围不符', counters.readRange],
      ['缺少缓存上下文', counters.readContext],
      ['文件状态或对齐不符', counters.readStream],
      ['缓冲区不可用', counters.readBuffer],
      ['未覆盖完整缓存块', counters.readNoFullBlock],
    ] },
  ] as const;
  return (
    <section className="rbc-v12-panel rbc-v12-admission" aria-labelledby="v12-admission">
      <h2 id="v12-admission">准入诊断</h2>
      <p>全机累计次数，仅列出部分原因。文件打开与读取分别计数，无法据此推算实际读盘量。</p>
      <div className="rbc-v12-groups">
        {groups.map(({ title, rows }) => (
          <div key={title}>
            <h3>{title}</h3>
            <dl className="rbc-v12-config">
              {rows.map(([label, value]) => value !== undefined && (
                <div key={label}><dt>{label}</dt><dd>{integer.format(BigInt(value))}</dd></div>
              ))}
            </dl>
          </div>
        ))}
      </div>
    </section>
  );
}

function unavailableDescription(status: Extract<ActiveV12, { state: 'unavailable' }>) {
  switch (status.reason) {
    case 'port_not_found':
      return '驱动正在运行，遥测端口未启用。';
    case 'port_access_denied':
      return '驱动正在运行，桥接进程没有读取遥测的权限。';
    default:
      return `驱动正在运行，遥测读取失败（${status.code}）。`;
  }
}

export default function V12Status({ status, stale }: { status: ActiveV12; stale: boolean }) {
  if (status.state === 'unavailable') {
    return (
      <section className="rbc-v12-dashboard" aria-labelledby="v12-title">
        <header className="rbc-v12-hero" data-rbc-native-glass="" data-rbc-glass-id="v12-overview">
          <div>
            <h1 id="v12-title">过滤驱动状态</h1>
            <p role="status">{stale ? `遥测暂时未能刷新。上次结果：${unavailableDescription(status)}` : unavailableDescription(status)}</p>
          </div>
          <dl className="rbc-v12-overview-values">
            <div><dt>驱动</dt><dd>{stale ? '未确认' : '运行中'}</dd></div>
            <div><dt>实时遥测</dt><dd>{stale ? '刷新失败' : '不可用'}</dd></div>
          </dl>
        </header>
      </section>
    );
  }

  const hitRate = formatHitRate(status.readHits, status.eligibleReadRequests);
  const cacheStats = [
    ['已准入的读请求', integer.format(BigInt(status.eligibleReadRequests))],
    ['L1 命中', integer.format(BigInt(status.readHits))],
    ['L1 命中字节', integer.format(BigInt(status.readHitBytes))],
    ['缓存占用字节', integer.format(BigInt(status.cacheBytes))],
  ];
  const configuration = [
    ['缓存预算', `${integer.format(status.cacheBudgetMb)} MiB`],
    ['缓存块大小', `${integer.format(status.blockBytes)} B`],
    ['读缓存', status.readEnabled ? '启用' : '停用'],
    ['回写', status.writeBackEnabled ? '启用' : '停用'],
    ['L2', status.l2Enabled ? '启用' : '停用'],
  ];

  return (
    <section className="rbc-v12-dashboard" aria-labelledby="v12-title">
      <header className="rbc-v12-hero" data-rbc-native-glass="" data-rbc-glass-id="v12-overview">
        <div>
          <h1 id="v12-title">{status.driverVersion.startsWith('13.') ? 'V13' : 'V12'} 状态</h1>
          <p>{/^\d+\.\d+\.\d+\.\d+$/.test(status.driverVersion)
            ? `驱动 ${status.driverVersion}`
            : `核心版本 ${status.driverVersion} · 驱动包版本未提供`}</p>
        </div>
        <div className="rbc-v12-meter">
          <div className="rbc-v12-meter-heading">
            <span id="v12-hit-rate">L1 命中率</span>
            <strong>{hitRate?.text ?? '—'}</strong>
          </div>
          {hitRate !== null && <meter aria-labelledby="v12-hit-rate" aria-valuetext={hitRate.text}
            min={0} max={100} value={hitRate.value} />}
          <p>{hitRate === null
            ? (status.readHits === '0' ? '尚无已准入的读请求' : '计数暂不同步，等待下次采样')
            : (status.readHits === '0' ? '已准入的读取尚未命中 L1' : '按已准入的读请求计算')}</p>
        </div>
      </header>

      {stale && <p className="rbc-v12-stale" role="status">遥测暂时未能刷新，显示上一次结果。</p>}
      <div className="rbc-v12-detail">
        <section className="rbc-v12-panel" aria-labelledby="v12-activity" data-rbc-native-glass="" data-rbc-glass-id="v12-activity">
          <h2 id="v12-activity">读缓存统计</h2>
          <dl className="rbc-v12-metrics">
            {cacheStats.map(([label, value]) => (
              <div key={label}><dt>{label}</dt><dd>{value}</dd></div>
            ))}
          </dl>
        </section>
        <section className="rbc-v12-panel" aria-labelledby="v12-config" data-rbc-native-glass="" data-rbc-glass-id="v12-config">
          <h2 id="v12-config">驱动配置</h2>
          <dl className="rbc-v12-config">
            {configuration.map(([label, value]) => (
              <div key={label}><dt>{label}</dt><dd>{value}</dd></div>
            ))}
          </dl>
        </section>
      </div>
      {status.admission && <AdmissionPanel counters={status.admission} />}
    </section>
  );
}

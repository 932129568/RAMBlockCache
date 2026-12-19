/**
 * HTTP 传输实现 —— 浏览器侧唯一出口，只与同机桥接进程通信。
 * 绝不直接触碰驱动设备；IOCTL 由 bridge/server 在特权上下文执行。
 *
 * 运行时校验使用 zod：协议漂移（字段缺失 / 类型变化）会在此暴露为 DECODE 错误，
 * 而不是以 undefined 悄悄流入渲染层。
 */

import ky, { HTTPError, TimeoutError } from 'ky';
import { unknown as unknownSchema, type ZodMiniType } from 'zod/mini';
import { appliedConfigSchema, configSchema, eventListSchema, logListSchema, statsSchema, versionSchema, volumeListSchema } from '@protocol/v11-rpc';
import { RB_MSG, RB_PROTOCOL_VERSION } from '@protocol/constants';
import type {
  RbConfig,
  RbEventQuery,
  RbInvalidateRange,
  RbStats,
  RbVolumeAttach,
  RbVolumeList,
  RbVolumeSet,
} from '@protocol/types';
import type { BridgeError, RbTransport, Result, TraceEvent } from './transport';
import { err, ok } from './transport';

/* ---------------- 传输实现 ---------------- */

interface RpcBody {
  method: number;
  params?: unknown;
}

export class HttpTransport implements RbTransport {
  readonly timeoutMs: number;
  private readonly client: typeof ky;
  private readonly onTrace?: ((t: TraceEvent) => void) | undefined;

  constructor(baseUrl = '/rb', timeoutMs = 1500, onTrace?: (t: TraceEvent) => void) {
    this.timeoutMs = timeoutMs;
    this.onTrace = onTrace;
    this.client = ky.create({
      prefix: baseUrl, // [FIX] ky 2.x 由 prefixUrl 更名而来
      timeout: timeoutMs,
      retry: 0, // 控制通道不做自动重试，避免重复触发有副作用的 IOCTL
      headers: { 'content-type': 'application/json' },
    });
  }

  /* [PERF-UI 2026-11-04] 慢命令白名单：detach 强制前置 flush（脏多/盘慢时秒级）、
   * attach 走几何/挂栈、flush 同步回写——它们的内核 IRP 无 cancel 例程，桥接会
   * 等到真正完成；前端 1500ms 全局超时只会制造"控制通道无响应"假报警
   * （实测 detach 刷脏 8s）。命令完成语义不变，只是允许它把话说完。 */
  private static SLOW_MS: Record<number, number> = {
    3: 30000,   // FLUSH
    6: 30000,   // SET_VOLUME（切直写强制刷脏）
    8: 30000,   // ATTACH_VOLUME
  };

  /* [PERF-UI 2026-11-04] 只读查询的排队弹性：桥接是单线程服务，慢命令执行期间
   * （detach 刷脏可达数秒）所有轮询请求都在服务端排队——它们不是"失败"，只是
   * 还没轮到。只读方法无副作用，超时后重试是安全的：
   *   · 首次超时后重试一次，超时预算放宽到 8s（覆盖排队 + 执行）
   *   · 仍失败才报错 → 只有真故障（桥接死/驱动挂）才会弹"控制通道无响应"
   * 有副作用的命令（SET_CONFIG/PANIC/FLUSH 等）保持零重试，绝不复放。 */
  private static READONLY = new Set([1, 4, 7, 9, 10, 14]);

  /** [FIX 2026-11-13] 只读重试的放宽预算，独立常量以便错误文案报告真实值 */
  private static RETRY_TIMEOUT_MS = 8000;

  private async call<T>(
    method: number,
    schema: ZodMiniType<T>,
    params?: unknown,
  ): Promise<Result<T>> {
    const body: RpcBody = params === undefined ? { method } : { method, params };
    const t0 = performance.now();
    const readonly = HttpTransport.READONLY.has(method);
    const firstTimeout = HttpTransport.SLOW_MS[method] ?? this.timeoutMs;
    /* [FIX 2026-11-13] 记录「这次实际生效的超时预算」，失败时用它生成文案。
     * 旧实现固定用 this.timeoutMs(1500) 拼消息，导致 30s 的 FLUSH/ATTACH
     * 超时被报成「1500ms 无响应」，误导用户以为控制通道卡死。 */
    let effectiveTimeout = firstTimeout;

    let payload: unknown;
    try {
      try {
        payload = await this.client
          .post('rpc', { json: body, timeout: firstTimeout })
          .json();
      } catch (e) {
        /* [FIX 2026-11-13] 只对**超时**重试。旧实现对只读方法的任何错误都重试，
         * 包括 503（驱动未加载）与 401（权限不足）——这两类重试不可能成功，
         * 只是把失败延迟一倍并把真实原因淹没在第二次错误里。 */
        if (!readonly || !(e instanceof TimeoutError)) throw e;
        // 只读：超时通常只是排队，放宽预算重试一次
        this.onTrace?.({ method, ok: false, ms: performance.now() - t0 });
        effectiveTimeout = HttpTransport.RETRY_TIMEOUT_MS;
        payload = await this.client
          .post('rpc', { json: body, timeout: effectiveTimeout })
          .json();
      }
    } catch (e) {
      this.onTrace?.({ method, ok: false, ms: performance.now() - t0 });
      return err<T>(this.mapNetworkError(e, method, effectiveTimeout));
    }
    const ms = performance.now() - t0;

    // 桥接层以统一信封返回：{ status, win32?, data }
    const envelope = payload as {
      status?: number;
      win32?: number;
      message?: string;
      data?: unknown;
    };

    if (envelope.status !== 0) {
      this.onTrace?.({ method, ok: false, ms });
      return err<T>({
        code: 'NT_STATUS',
        message: envelope.message ?? `IOCTL 0x${method.toString(16)} 应答非零状态`,
        ntStatus: envelope.status,
        win32: envelope.win32,
      });
    }

    const parsed = schema.safeParse(envelope.data);
    if (!parsed.success) {
      this.onTrace?.({ method, ok: false, ms });
      return err<T>({
        code: 'DECODE',
        message: `应答结构不符合协议（${parsed.error.issues[0]?.path.join('.') || '根节点'}）`,
      });
    }

    this.onTrace?.({ method, ok: true, ms });
    return ok(parsed.data);
  }

  private mapNetworkError(e: unknown, method: number, timeoutMs: number): BridgeError {
    if (e instanceof TimeoutError) {
      return {
        code: 'TIMEOUT',
        message: `控制通道 ${timeoutMs}ms 无响应`,
        ioctl: method,
      };
    }
    if (e instanceof HTTPError) {
      const status = e.response.status;
      if (status === 503) {
        return { code: 'DRIVER_ABSENT', message: '驱动未加载或桥接未以管理员运行' };
      }
      if (status === 401 || status === 403) {
        return { code: 'PERMISSION', message: '权限不足，需要管理员权限' };
      }
      return { code: 'IOCTL_FAILED', message: `桥接返回 HTTP ${status}` };
    }
    return { code: 'UNREACHABLE', message: '桥接进程不可达，请先启动 bridge 服务' };
  }

  async getVersion() {
    const result = await this.call(RB_MSG.GET_VERSION, versionSchema);
    // [FIX 2026-12-13] A decoded version is usable only if it matches the control protocol.
    if (result.ok && result.value.ProtocolVersion !== RB_PROTOCOL_VERSION) {
      return err<typeof result.value>({
        code: 'PROTO_MISMATCH',
        message: `驱动协议 v${result.value.ProtocolVersion}，控制台需要 v${RB_PROTOCOL_VERSION}。`,
      });
    }
    return result;
  }
  getStats() {
    // 部分字段强校验、其余按协议透传；返回类型按完整 RB_STATS 断言，
    // 未声明字段的可靠性由 bridge/server 的结构化解码保证。
    return this.call(RB_MSG.GET_STATS, statsSchema as unknown as ZodMiniType<RbStats>);
  }
  getConfig() {
    return this.call(RB_MSG.GET_CONFIG, configSchema as unknown as ZodMiniType<RbConfig>);
  }
  getVolumes() {
    // 与 stats/config 同一模式：schema 只校验 number 层，WriteMode 的字面量收窄由协议类型断言承接
    return this.call(RB_MSG.GET_VOLUMES, volumeListSchema as unknown as ZodMiniType<RbVolumeList>);
  }
  getLog() {
    return this.call(RB_MSG.GET_LOG, logListSchema);
  }
  getEvents(query: RbEventQuery) {
    return this.call(RB_MSG.GET_EVENTS, eventListSchema, query);
  }

  private async command(method: number, params?: unknown): Promise<Result<void>> {
    const res = await this.call(method, unknownSchema(), params);
    return res.ok ? ok(undefined) : err(res.error);
  }

  async setConfig(input: RbConfig): Promise<Result<RbConfig | undefined>> {
    const reply = await this.call(RB_MSG.SET_CONFIG, unknownSchema(), input);
    if (!reply.ok) return reply;
    const config = appliedConfigSchema.safeParse(reply.value);
    return ok(config.success ? config.data : undefined);
  }
  setVolume(input: RbVolumeSet) {
    return this.command(RB_MSG.SET_VOLUME, input);
  }
  attachVolume(input: RbVolumeAttach) {
    return this.command(RB_MSG.ATTACH_VOLUME, input);
  }
  invalidateRange(input: RbInvalidateRange) {
    return this.command(RB_MSG.INVALIDATE_RANGE, input);
  }
  flush() {
    return this.command(RB_MSG.FLUSH);
  }
  panic() {
    return this.command(RB_MSG.PANIC);
  }
  panicClear() {
    return this.command(RB_MSG.PANIC_CLEAR);
  }
  exitSafeMode() {
    return this.command(RB_MSG.EXIT_SAFE_MODE);
  }
}

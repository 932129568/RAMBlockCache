/**
 * 本机桥接服务（Hono + @hono/node-server）
 *
 * 职责边界：
 *  - 唯一被允许触碰 \\.\RAMBlockCache 的 Node 侧进程。
 *  - 只监听 127.0.0.1，不绑定 0.0.0.0；控制面不外泄。
 *  - 与前端 src/ 无运行时 import 关系，跨进程通信，天然无循环依赖；唯一例外是
 *    代码生成物 rb-config.generated.ts（纯类型/常量，由 src/ctl/rb_proto.h 生成）。
 *
 * [FIX 2026-10-31] 原生插件已接入（路径 B：cargo + napi-rs，见 bridge/native）。
 *  - 插件加载与设备打开分离：/health 用 native / deviceOpen 两个字段如实区分
 *    "插件缺失"与"设备不可达"，不再混为一谈。
 *  - 设备在每次 /rpc 前惰性打开（S7-14 自愈语义：设备消失后恢复即自动重开）。
 *  - 读命令（1/4/7/9/10/14）结构化解码返回 JSON；写命令（2/6/8/13）params
 *    编码全部就绪（SET_CONFIG 全量 156B / SET_VOLUME / ATTACH / INVALIDATE_RANGE）；
 *    驱动侧写命令实测留待隔离 TestMode 机（attach 红线，43 号 §8.2）。
 */

import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { startLogSink } from './log-sink.ts';   /* [FEAT-LOGQ] 驱动日志落盘 */
import { readFile } from 'node:fs/promises';
import { readFileSync, readdirSync, statSync, existsSync } from 'node:fs';   /* [FEAT-LOGUI] 日志目录访问 */
import { execFile } from 'node:child_process';
import path from 'node:path';
import { serve } from '@hono/node-server';
import { serveStatic } from '@hono/node-server/serve-static';
import { Hono, type Context } from 'hono';
import { pino } from 'pino';
import { z } from 'zod';
// [注意] Node 类型剥离（type-stripping）不解析无扩展名相对导入，必须写 .ts；
// 若未来把 bridge/ 纳入 tsc，需在 tsconfig 开 allowImportingTsExtensions。
import {
  decodeConfig,
  decodeEventList,
  decodeLogList,
  decodeStats,
  decodeVersion,
  decodeVolumes,
} from './proto-decode.ts';
import {
  RB_CONFIG_FIELDS,
  RB_CONFIG_SIZE,
} from '../../src/protocol/rb-config.generated.ts';

const log = pino({ name: 'rb-bridge' });

// 本包是 "type": "module"，ESM 作用域没有全局 require；
// [FIX 2026-10-31] 原先裸 require 的 ReferenceError 会被 catch 吞掉，
// 会导致插件构建成功后仍永远 503。显式 createRequire 才能真正加载 .node。
const require = createRequire(import.meta.url);

// [88 B-3 2026-11-07] default 5199; env override is probe-only (isolated cwd/port test).
const PORT = Number(process.env.RBC_BRIDGE_PORT ?? 5199);
const HOST = '127.0.0.1';
/** [FEAT-LOGUI] 驱动日志落盘目录（log-sink 与 /logs 路由共用同一路径） */
const LOG_DIR = path.join(process.env.ProgramData ?? 'C:/ProgramData', 'RAMBlockCache', 'logs');

/**
 * L2 容器容量上限。必须与驱动 `RB2_L2_MAX_GB`（src/driver/rbL2.c:59 = 128）、
 * WPF `MainViewModel.L2SizeGB`（clamp 1–128）、Web `SettingsPage.L2_MAX_GB` 四端一致。
 * 驱动对越界值是静默截断，所以服务端也必须在这里拒绝，而不是放行后靠驱动兜。
 */
const L2_MAX_GB = 128;

/**
 * 原生插件契约（见 bridge/native/README.md）。
 * 通过 createRequire 显式加载，避免打包工具把 .node 文件打进 bundle。
 */
/**
 * 原生插件契约（见 bridge/native/README.md）。
 * napi-derive 默认把 rb_open/rb_request/rb_close 导出为驼峰 rbOpen/rbRequest/rbClose。
 * 通过 createRequire 显式加载，避免打包工具把 .node 文件打进 bundle。
 */
interface NativeBridge {
  rbOpen(): void;
  rbRequest(type: number, payload: Buffer | null): Buffer;
  rbClose(): void;
  /** [FEAT-LOGQ] 分页日志（插件版本过旧时可能不存在） */
  rbLogPage?(fromSeq: number, maxCount: number): Buffer;
  rbBootCfg?(buf: Buffer): Buffer;
}

let native: NativeBridge | null = null;
let pluginError: string | null = null;
let deviceError: string | null = null;

function messageOf(e: unknown): string {
  return e instanceof Error ? e.message : String(e);
}

try {
  // 插件产物缺失时进入 catch（构建方式见 bridge/native/README.md）。
  // 注意：createRequire 以本文件（bridge/server/）为基准，../native 即 bridge/native。
  const loaded = require('../native/build/Release/rb_native.node') as NativeBridge;
  native = loaded;
  log.info('原生桥接插件已加载');
  try {
    loaded.rbOpen();
    log.info('控制设备 \\\\.\\RAMBlockCache 已打开');
  } catch (e) {
    // 设备不可达（驱动未启动/未以管理员运行）只记录，不否定插件本身
    deviceError = messageOf(e);
    log.warn({ deviceError }, '控制设备暂不可达，/rpc 前会惰性重试');
  }
} catch (e) {
  pluginError = messageOf(e);
  log.warn({ pluginError }, '原生桥接插件不可用，/rpc 将返回 503');
}

/**
 * 读命令 → 结构化解码器（载荷 = 应答缓冲剥掉 16B 信封后的部分）。
 * 未列出的消息回 base64 原文。
 */
const DECODERS: Record<number, (p: Buffer) => unknown> = {
  1: decodeStats, // GET_STATS
  4: decodeConfig, // GET_CONFIG
  7: decodeVolumes, // GET_VOLUMES
  9: decodeLogList, // GET_LOG
  10: decodeVersion, // GET_VERSION
  14: decodeEventList, // GET_EVENTS
};

/**
 * params(JSON) → 二进制载荷。入口先过 zod（服务端输入门，[适配 2026-10-31]），
 * 编码严格按 rb_proto.h 字段偏移写入；未列出的消息无载荷（返回 null）。
 */
const volumeSetSchema = z.object({
  Letter: z.string().min(1).max(2),
  ReadEnabled: z.number(),
  WriteEnabled: z.number(),
  WriteMode: z.number(),
});
const volumeAttachSchema = z.object({
  Letter: z.string().min(1).max(2),
  Attach: z.number(),
  ReadEnabled: z.number(),
  WriteEnabled: z.number(),
  WriteMode: z.number(),
});
const configSchema = z.record(z.string(), z.union([z.number(), z.string(), z.array(z.string())]));
const invalidateSchema = z.object({
  Letter: z.string().min(1).max(2),
  Offset: z.number(),
  Length: z.number(),
});
const eventQuerySchema = z.object({
  Cursor: z.number().nonnegative().default(0),
  MaxCount: z.number().int().min(1).max(64).default(64),
});

function encodeParams(method: number, params: unknown): Buffer | null {
  if (method === 14) {
    // RB_EVENT_QUERY：Cursor u64@0 / MaxCount u32@8（<=RB_EVENT_MAX）/ 对齐填充@12
    const q = eventQuerySchema.parse(params ?? {});
    const b = Buffer.alloc(16);
    b.writeBigUInt64LE(BigInt(q.Cursor), 0);
    b.writeUInt32LE(q.MaxCount, 8);
    return b;
  }
  if (method === 6) {
    // RB_VOLUME_SET：Letter wchar@0 / ReadEnabled u32@4 / WriteEnabled@8 / WriteMode@12（16B）
    const p = volumeSetSchema.parse(params ?? {});
    const b = Buffer.alloc(16);
    b.writeUInt16LE(letterCode(p.Letter), 0);
    b.writeUInt32LE(flag(p.ReadEnabled), 4);
    b.writeUInt32LE(flag(p.WriteEnabled), 8);
    b.writeUInt32LE(writemode(p.WriteMode), 12);
    return b;
  }
  if (method === 8) {
    // RB_VOLUME_ATTACH：Letter wchar@0 / Attach@4 / ReadEnabled@8 / WriteEnabled@12 / WriteMode@16（20B）
    const p = volumeAttachSchema.parse(params ?? {});
    const b = Buffer.alloc(20);
    b.writeUInt16LE(letterCode(p.Letter), 0);
    b.writeUInt32LE(flag(p.Attach), 4);
    b.writeUInt32LE(flag(p.ReadEnabled), 8);
    b.writeUInt32LE(flag(p.WriteEnabled), 12);
    b.writeUInt32LE(writemode(p.WriteMode), 16);
    return b;
  }
  if (method === 2) {
    // RB_CONFIG 全量回写（RB_CONFIG_SIZE 字节）：字段清单与偏移唯一来源是
    // rb-config.generated.ts（← src/ctl/rb_proto.h）。逐字段遍历生成表，
    // 结构上不可能再漏字段 —— 少编码一个字段，native lib.rs 的 8224B 全零缓冲
    // 会让驱动 RbApplyConfig 收到 0 并持久化（Web 保存时静默把 TinyLFU 清成 OFF）。
    const c = configSchema.parse(params ?? {}) as Record<string, unknown>;
    const b = Buffer.alloc(RB_CONFIG_SIZE);
    for (const f of RB_CONFIG_FIELDS) {
      if (f.kind === 'wchar2d') {
        const vf = Array.isArray(c[f.name]) ? (c[f.name] as unknown[]) : [];
        for (let i = 0; i < f.count; i++) {
          const raw = vf[i];
          const entry: string = typeof raw === 'string' ? raw : '';
          for (let j = 0; j < f.len; j++) {
            b.writeUInt16LE(j < entry.length ? entry.charCodeAt(j) & 0xffff : 0,
              f.offset + i * f.len * 2 + j * 2);
          }
        }
      } else {
        b.writeUInt32LE(u32(c[f.name]), f.offset);
      }
    }
    return b;
  }
  if (method === 13) {
    // RB_INVALIDATE_RANGE：Letter wchar@0 / Reserved u32@4 / Offset u64@8 / Length u64@16（24B）
    const p = invalidateSchema.parse(params ?? {});
    const b = Buffer.alloc(24);
    b.writeUInt16LE(letterCode(p.Letter), 0);
    b.writeBigUInt64LE(BigInt(clampNonNeg(p.Offset)), 8);
    b.writeBigUInt64LE(BigInt(clampNonNeg(p.Length)), 16);
    return b;
  }
  return null;
}

/** u32 字段：非法/越界一律 0（SET_CONFIG 是全量回写，缺字段按 0 会关功能——
 * 因此调用方必须传完整 RbConfig，前端表单以 GET_CONFIG 原文为基底做读改写） */
function u32(v: unknown): number {
  const n = Number(v);
  if (!Number.isFinite(n) || n < 0) return 0;
  return Math.min(Math.trunc(n), 0xffffffff);
}

/** u64 字段：负数/非法按 0，上界按 2^53-1（协议数值约定见 protocol/types.ts） */
function clampNonNeg(v: unknown): number {
  const n = Number(v);
  if (!Number.isFinite(n) || n < 0) return 0;
  return Math.min(Math.trunc(n), Number.MAX_SAFE_INTEGER);
}

/** wchar 卷盘符：'D' → 0x0044；非法输入按 0（驱动按空盘符拒绝，不猜默认卷） */
function letterCode(v: unknown): number {
  if (typeof v !== 'string' || v.length === 0) return 0;
  return v.charCodeAt(0) & 0xffff;
}

/** 0/1 开关字段：仅 1 视为真，其余一律 0（保守，不猜） */
function flag(v: unknown): number {
  return Number(v) === 1 ? 1 : 0;
}

/** 写模式：仅 0/1/2 合法（RB_WRITEMODE_*），越界回退 2=GLOBAL（跟随全局，最少意外） */
function writemode(v: unknown): number {
  const n = Number(v);
  return n === 0 || n === 1 ? n : 2;
}

const app = new Hono();

/* ===== [FIX D5-REWRITE 2026-11-21] 跨源副作用防线（全局，注册在所有路由之前）=====
 *
 * 威胁模型：浏览器跨源「简单请求」（text/plain / form-urlencoded 等）**不发预检**，
 * 但**必带 Origin 头**。⇒ 用户用浏览器打开任意恶意网页，该页即可对本机
 * 127.0.0.1:5199 发起有副作用的 POST（响应读不到，但副作用已经发生）。
 * 本服务所有写操作都是 POST，所以必须拦。
 *
 * 原实现的三个独立缺陷（均已实测复现，不是推断）：
 *  1. **注册位置错**：原 `app.use('/rpc', ...)` 写在 14 条业务路由**之后**。
 *     Hono 的中间件只作用于「注册在它之后」的路由 ⇒ 5 个业务写接口全裸奔
 *     （bootcfg / logs/open / l2 / excl / rbfeat）。
 *     ⚠ **本条注释里绝不能出现 bootcfg 路由的字面量**：check_proto_sync.py 用
 *     `ts.find()` 找**第一个**匹配来定位路由段，注释先出现该字面量会让门禁
 *     把注释块当路由段解析 ⇒ 假 FAIL（2026-11-21 实测踩过两次，这是第二版）。
 *  2. **前缀没覆盖生产端点**：`app.use('/rpc')` 只匹配 `/rpc` 及其子路径，
 *     生产用的那个 `/rb` + `/rpc` 端点不被覆盖。实测带 `Origin: http://evil.com`
 *     → 200（应为 403）。
 *  3. **端口写死 5199**：`RBC_BRIDGE_PORT` 可覆盖（:58 `PORT`），dev 下前端在 **5178**
 *     经 vite proxy 转发（`vite.config.ts` 的 `changeOrigin: false` ⇒ 浏览器 Origin
 *     原样透传）⇒ 写死 5199 会把 dev 模式自身的**合法**请求也 403 掉。改为按 hostname+port 校验。
 *
 * 方法白名单：只拦可能导致副作用的 POST/PUT/PATCH/DELETE。GET/HEAD/OPTIONS 放行——
 * 跨源读不到响应体（本服务不发 CORS 头），所有写操作都是 POST。这样既堵死攻击面，
 * 又不会把静态托管/健康检查打坏。
 *
 * 为什么不担心伪造：Origin 由浏览器强制写入，网页脚本**无法**改写。放行本机
 * dev 端口（5178）不削弱防线——恶意网页的 Origin 只能是它自己的域名。
 */
const MUTATING_METHODS = new Set(['POST', 'PUT', 'PATCH', 'DELETE']);
/** 允许的 Origin 端口：生产桥接端口 + dev vite 端口（5178，见 vite.config.ts server.port）。 */
const ALLOWED_ORIGIN_PORTS = new Set<number>([PORT, 5178]);

app.use('*', async (c, next) => {
  if (MUTATING_METHODS.has(c.req.method.toUpperCase())) {
    const origin = c.req.header('origin');
    if (origin) {
      let ok = false;
      try {
        const u = new URL(origin);
        const host = u.hostname;
        const isLocal = host === '127.0.0.1' || host === 'localhost' || host === '[::1]' || host === '::1';
        const port = u.port ? Number(u.port) : (u.protocol === 'https:' ? 443 : 80);
        ok = isLocal && ALLOWED_ORIGIN_PORTS.has(port);
      } catch {
        ok = false;   /* Origin 不是合法 URL ⇒ 按不可信处理（原实现 catch 后 host='' 也走拒绝，等价） */
      }
      if (!ok) {
        log.warn({ origin, method: c.req.method, path: c.req.path }, 'cross-origin mutating request blocked');
        return c.json({ status: -1, message: 'cross-origin control forbidden' }, 403);
      }
    }
  }
  await next();
});

const healthHandler = (c: Context) =>
  c.json({
    ok: true,
    native: native !== null,
    deviceOpen: native !== null && deviceError === null,
    pluginError,
    deviceError,
    pid: process.pid,
    node: process.version,
  });

app.get('/health', healthHandler);

/* ===== [FEAT-LOGUI 2026-11-05] 落盘日志访问面 =====
 * 背景：驱动日志已由 log-sink 落盘到 LOG_DIR（512 条环×96 字符的持久化副本），
 * 但用户/支持人员无法直接访问——故障复盘仍需手工找路径。本组路由把"看日志"
 * 变成一次点击：列表 / 尾部读取 / 在资源管理器中打开目录。
 * 安全：仅本机 127.0.0.1；文件名白名单（driver-YYYYMMDD.log[.N]），
 * 绝不拼接用户输入的任意路径（防目录穿越）。 */
function listLogFiles(): { name: string; size: number; mtime: number }[] {
  try {
    return readdirSync(LOG_DIR)
      .filter((n) => /^driver-\d{8}\.log(\.\d)?$/.test(n))
      .map((name) => {
        const st = statSync(path.join(LOG_DIR, name));
        return { name, size: st.size, mtime: st.mtimeMs };
      })
      .sort((a, b) => b.name.localeCompare(a.name));
  } catch {
    return [];
  }
}

/* [USER-REQ 2026-11-05] 开机行为策略（IOCTL 0x80A）：
 * 读写 Parameters\AutoAttach 与 ResumeOnBoot，并回传上次加速卷列表。
 * 语义：默认 AutoAttach=0 / ResumeOnBoot=1 —— 开机不自动全开，只恢复
 * 用户上次手动加速过的盘。 */
app.get('/rb/bootcfg', async (c) => {
  if (!native) return c.json({ error: '原生插件未加载' }, 503);
  try {
    const buf = Buffer.alloc(80);
    buf.writeUInt32LE(1, 0);   // Get = 1
    const out = native.rbBootCfg?.(buf);
    if (!out) return c.json({ error: '插件版本过旧（缺 rbBootCfg）' }, 501);
    return c.json({
      AutoAttach: out.readUInt32LE(4),
      ResumeOnBoot: out.readUInt32LE(8),
      ResumeLetters: out.toString('utf16le', 16, 16 + 64).replace(/\u0000+$/, ''),
    });
  } catch (e) {
    return c.json({ error: messageOf(e) }, 500);
  }
});

app.post('/rb/bootcfg', async (c) => {
  if (!native) return c.json({ error: '原生插件未加载' }, 503);
  try {
    const body = (await c.req.json()) as { AutoAttach?: number; ResumeOnBoot?: number };
    const buf = Buffer.alloc(80);
    buf.writeUInt32LE(0, 0);   // Get = 0（写入）
    buf.writeUInt32LE(body.AutoAttach === undefined ? 0xff : body.AutoAttach ? 1 : 0, 4);
    buf.writeUInt32LE(body.ResumeOnBoot === undefined ? 0xff : body.ResumeOnBoot ? 1 : 0, 8);
    const out = native.rbBootCfg?.(buf);
    if (!out) return c.json({ error: '插件版本过旧（缺 rbBootCfg）' }, 501);
    return c.json({
      ok: true,
      AutoAttach: out.readUInt32LE(4),
      ResumeOnBoot: out.readUInt32LE(8),
      ResumeLetters: out.toString('utf16le', 16, 16 + 64).replace(/\u0000+$/, ''),
    });
  } catch (e) {
    return c.json({ error: messageOf(e) }, 500);
  }
});

app.get('/rb/logs', (c) =>
  c.json({ dir: LOG_DIR, exists: existsSync(LOG_DIR), files: listLogFiles() }),
);

app.get('/rb/logs/:name', (c) => {
  const name = c.req.param('name');
  if (!/^driver-\d{8}\.log(\.\d)?$/.test(name)) {
    return c.json({ error: '非法文件名' }, 400);
  }
  const full = path.join(LOG_DIR, name);
  if (!existsSync(full)) return c.json({ error: '文件不存在' }, 404);
  try {
    const text = readFileSync(full, 'utf8');
    /* 只回尾部 512KB：日志文件可达 8MB，整包回传会卡住前端 */
    const MAX = 512 * 1024;
    const tail = text.length > MAX ? text.slice(text.length - MAX) : text;
    return c.json({ name, size: text.length, truncated: text.length > MAX, text: tail });
  } catch (e) {
    return c.json({ error: String(e) }, 500);
  }
});

/* [P1-7 2026-11-20] 会话隔离守卫：桥接可能由 SYSTEM/ONSTART 计划任务拉起
 * （会话 0，无交互桌面）。此时 execFile 一个 GUI 进程不会报错，而是**真的**
 * 在会话 0 里创建一个用户永远看不到的实例，并且它不会自行退出——
 * 每点一次「打开日志目录」就多一个常驻几十 MB 的僵尸 explorer。
 * 本服务是纯 HTTP 后端，拿不到调用者的会话 id（ProcessIdToSessionId 要原生绑定），
 * 只能做保守判定：**没有"当前存在交互式登录用户"的证据，就不创建进程**，
 * 改为回 `ok:false + dir`，由前端降级为「显示/复制路径」。
 * 反例（会话 0）的两个可观测量：SESSIONNAME=Services、USERNAME 缺失。 */
function isInteractiveSession(): boolean {
  const sname = process.env.SESSIONNAME;
  if (sname !== undefined && /^services$/i.test(sname)) return false;
  if (!process.env.USERNAME) return false;
  return true;
}

app.post('/rb/logs/open', (c) => {
  try {
    if (!existsSync(LOG_DIR)) return c.json({ ok: false, error: '日志目录尚不存在（驱动未产生日志）' });
    if (!isInteractiveSession()) {
      log.info({ dir: LOG_DIR }, '会话 0：已抑制 GUI 进程创建');
      return c.json({
        ok: false,
        dir: LOG_DIR,
        suppressed: 'session0',
        error: '桥接运行在服务会话中（无交互桌面），无法弹出资源管理器；请手动打开该目录',
      });
    }
    /* explorer 选中目录：Windows 专用，失败不影响其它功能。
     * windowsHide + 错误回调：原实现既没开 hide 也没接 err，
     * 进程创建失败时异常落在回调外，成为 unhandledRejection 噪音。 */
    execFile('explorer.exe', [LOG_DIR], { windowsHide: true }, (err) => {
      if (err) log.warn({ err: messageOf(err) }, '打开日志目录失败');
    });
    return c.json({ ok: true, dir: LOG_DIR });
  } catch (e) {
    return c.json({ ok: false, error: String(e) });
  }
});

// [适配 2026-10-31] SPA 同源形态：控制台由本服务直接托管（5199），
// 前端 http-transport 的相对前缀 /rb 命中同端口，不再依赖 vite 代理。
app.get('/rb/health', healthHandler);

// ---- [99 §2] RB2 特性开关通道（Features\Flags 热生效）----
// 通过 rbfeatctl.exe 子进程（严格 argv 白名单，无 shell）：flags on/off + 内建
// refresh（rbfeatctl flags 命令自身发 RB2_IOCTL_REFRESH）。WBCOAL 在 CLI 已拦
// （bit8 红线），此处白名单再封一层；L2/MEMGUARD 需语义参数，仅读展示。
// exe 定位：payload 根（webconsole.zip 解析后的上级）→ dist 内 → cwd，取先存在者。
// 惰性解析（distDir 在本文件后段才声明；exe 每次解析成本可忽略）
function rbfeatExe(): string | null {
  // 不用工作目录相对路径（88 B-3 门禁禁令）：payload 布局下 exe 在 dist 上级，
  // 扁平布局下在 dist 内，两条路径已覆盖。
  const cands = [
    path.join(distDir, '..', 'rbfeatctl.exe'),
    path.join(distDir, 'rbfeatctl.exe'),
  ];
  return cands.find((p) => existsSync(p)) ?? null;
}

function rbfeatRun(args: string[]): Promise<{ code: number; out: string }> {
  return new Promise((resolve) => {
    const exe = rbfeatExe();
    if (!exe) { resolve({ code: -1, out: 'rbfeatctl.exe not found (payload layout?)' }); return; }
    execFile(exe, args, { timeout: 8000, windowsHide: true }, (err, stdout, stderr) => {
      const ec = (err as (NodeJS.ErrnoException & { code?: number | string }) | null);
      const code = typeof ec?.code === 'number' ? ec.code : ec ? 1 : 0;
      resolve({ code, out: String(stdout || '') + String(stderr || '') });
    });
  });
}

function rbfeatParseFlags(out: string): { stats: Record<string, number> | null } {
  const line = out.split(/\r?\n/).find((l) => l.trim().startsWith('{'));
  if (!line) return { stats: null };
  try { return { stats: JSON.parse(line) as Record<string, number> }; } catch { return { stats: null }; }
}

app.get('/rb/rbfeat', async (c) => {
  const st = await rbfeatRun(['stats', '-json']);
  const l2 = await rbfeatRun(['l2', 'status']);
  const excl = await rbfeatRun(['excl']);
  return c.json({
    exe: rbfeatExe() ? 'found' : 'missing',
    code: st.code,
    stats: rbfeatParseFlags(st.out).stats,
    l2: l2.out.slice(0, 500),
    excl: excl.out.slice(0, 1000),
  });
});

// [101] L2 容器管理：enable 需 letter + GB（容器=卷上文件 RAMBoostL2c.bin / 索引 RAMBoostL2c.idx，
// 非破坏性 FILE_OPEN_IF）；约束=4K 块几何 / 单加速卷 / 与 WBCOAL 互斥（CLI 强制）。
app.post('/rb/l2', async (c) => {
  const body = await c.req.json().catch(() => null) as { op?: unknown; letter?: unknown; gb?: unknown } | null;
  const op = String(body?.op ?? '');
  if (op === 'enable') {
    const letter = String(body?.letter ?? '').toUpperCase().replace(/[^A-Z]/g, '').slice(0, 1);
    /* [FIX 2026-11-13] 两处修正：
     *  ① 上限 512 → 128：驱动 RB2_L2_MAX_GB=128（rbL2.c:59）对越界是**静默截断**，
     *    这里放行 512 等于让用户以为配了 256GB，实际只有 128GB，且全程无提示。
     *  ② 非法 gb 不再被夹成 1：旧式 `Math.max(1, Math.min(512, NaN||0))` 把
     *    `gb:"abc"` / `gb:0` 变成 1GB，于是「参数写错」表现为「成功创建了一个
     *    1GB 容器」。现在明确拒绝，让调用方看到 400 而不是一个假成功。 */
    const raw = Math.trunc(Number(body?.gb));
    const gb = Number.isFinite(raw) ? raw : 0;
    if (!letter || gb < 1 || gb > L2_MAX_GB)
      return c.json({ code: -2, out: `need letter A-Z and gb 1-${L2_MAX_GB}` }, 400);
    const r = await rbfeatRun(['l2', 'enable', letter + ':', String(gb)]);
    const s = await rbfeatRun(['l2', 'status']);
    return c.json({ code: r.code, out: (r.out + s.out).slice(0, 800) });
  }
  if (op === 'disable') {
    const r = await rbfeatRun(['l2', 'disable']);
    const s = await rbfeatRun(['l2', 'status']);
    return c.json({ code: r.code, out: (r.out + s.out).slice(0, 800) });
  }
  return c.json({ code: -2, out: 'op must be enable|disable' }, 400);
});

// [101] 排除集管理：原生注册表操作（rbfeatctl excl add/del/def，REFRESH 热载）。
app.post('/rb/excl', async (c) => {
  const body = await c.req.json().catch(() => null) as { op?: unknown; name?: unknown; on?: unknown } | null;
  const op = String(body?.op ?? '');
  if (op === 'add' || op === 'del') {
    const nm = String(body?.name ?? '').trim().replace(/[^A-Za-z0-9_.\- ]/g, '').slice(0, 60);
    if (!nm) return c.json({ code: -2, out: 'need process image name' }, 400);
    const r = await rbfeatRun(['excl', op, nm]);
    const s = await rbfeatRun(['excl']);
    return c.json({ code: r.code, out: (r.out + '||' + s.out).slice(0, 1200) });
  }
  if (op === 'def') {
    const on = body?.on === true;
    const r = await rbfeatRun(['excl', 'def', on ? 'on' : 'off']);
    const s = await rbfeatRun(['excl']);
    return c.json({ code: r.code, out: (r.out + '||' + s.out).slice(0, 1200) });
  }
  return c.json({ code: -2, out: 'op must be add|del|def' }, 400);
});

app.post('/rb/rbfeat', async (c) => {
  const body = await c.req.json().catch(() => null) as { name?: unknown; on?: unknown } | null;
  const name = String(body?.name ?? '').toUpperCase();
  const on = body?.on === true;
  // 白名单：PREFETCH/HOT/THERMAL/ETW 四个热开关。
  // L2 需 letter+GB 语义参数（走 l2 enable，CLI 保留）；MEMGUARD 语义未审计，暂不放开。
  // [2026-11-22] WBCOAL 从白名单【移出】：原白名单含 'WBCOAL' 与本处注释
  // 「红线封禁，此处再封」直接矛盾——注释声称封了，代码实际放行，属假防线。
  // 红线不交由 UI 决定，故在 HTTP 层显式 403，且不与「名字不合法」共用 400：
  // 前者是红线，后者是拼写错误，混在一起会让调用方以为是笔误。
  if (name === 'WBCOAL') {
    log.warn({ path: c.req.path }, 'WBCOAL toggle refused at bridge (red line)');
    return c.json({ code: -4, out: 'WBCOAL 为红线项，控制面禁止经 Web 桥接开启或关闭' }, 403);
  }
  if (!['PREFETCH', 'HOT', 'THERMAL', 'ETW'].includes(name)) {
    return c.json({ code: -2, out: `feature name not allowed: ${name}` }, 400);
  }
  // WBCOAL 已在上方被 403 拦下，不再到达此处；L2 互斥由 CLI 强制，此处透传如实回显。
  const set = await rbfeatRun(['flags', on ? 'on' : 'off', name]);
  const st = await rbfeatRun(['stats', '-json']);
  return c.json({
    code: set.code,
    out: set.out.slice(0, 500),
    stats: rbfeatParseFlags(st.out).stats,
  });
});

const rpcHandler = async (c: Context) => {
  if (!native) {
    // 插件未链接 → 前端映射 DRIVER_ABSENT（见 http-transport mapNetworkError 503 分支）
    return c.json(
      {
        status: -1,
        message: '原生桥接插件未链接。请先构建 bridge/native（见该目录 README.md），再重启本服务。',
        pluginError,
      },
      503,
    );
  }

  // 惰性打开设备（幂等）：设备级失效（Win32 2/6/21）后插件已自行作废句柄，
  // 这里重试 open 即完成自愈；失败 → 503，前端映射 DRIVER_ABSENT。
  try {
    native.rbOpen();
    deviceError = null;
  } catch (e) {
    deviceError = messageOf(e);
    return c.json({ status: -1, message: deviceError, deviceError }, 503);
  }

  let body: { method?: number; params?: unknown };
  try {
    body = await c.req.json();
  } catch {
    return c.json({ status: -1, message: '请求体不是合法 JSON' }, 400);
  }

  if (typeof body.method !== 'number') {
    return c.json({ status: -1, message: '缺少数值型 method 字段' }, 400);
  }

  try {
    const payload =
      body.params === undefined ? null : encodeParams(body.method, body.params);
    /* [PERF-UI 2026-11-04] 慢命令说明（不能伪异步）：napi 调用绑定本线程
     * 的 IOCTL 句柄，无法搬到 Worker；libuv 线程池只服务文件系统调用。
     * detach 强制前置 flush 实测 4.7s——此前前端 1500ms 超时制造"控制通道
     * 无响应"假报警（实际命令在后台完整成功）。前端已按方法分档超时
     * （http-transport.SLOW_MS：flush/setVolume/attach=30s），服务端保持
     * 同步真值语义。 */
    const raw = native.rbRequest(body.method, payload);
    const decode = DECODERS[body.method];
    return c.json({
      status: 0,
      data: decode ? decode(raw.subarray(16)) : raw.toString('base64'),
    });
  } catch (e) {
    // 驱动 NTSTATUS / Win32 错误：以 200 信封回传（status=-1），
    // 前端走 NT_STATUS 分支显示真实原因，而不是丢失语义的 HTTP 500。
    const message = messageOf(e);
    log.error({ message, method: body.method }, 'IOCTL 调用失败');
    return c.json({ status: -1, message });
  }
};

// 两个 RPC 端点共用同一 handler。`/rb/rpc` 是**生产形态**（经 vite proxy 或直连）；
// `/rpc` 保留给旧调用方与 CLI。跨源防护已由文件顶部全局中间件统一负责，
// 此处不再各自挂一份（原实现挂在这里，既漏了 /rb/rpc，也漏了 5 个业务 POST）。
app.post('/rpc', rpcHandler);
app.post('/rb/rpc', rpcHandler);

// —— SPA 托管（生产形态：npm run build 后由桥接同端口直出，无需 vite dev）——
// Hash 路由设计（41 号 §11.9 router.tsx）使服务端只需兜底 '/' 与静态资源。
// [88 B-3 2026-11-07] cwd-independent: bridge/server/index.ts -> up two levels
// to webconsole/ (dev: web/) -> dist/. SYSTEM/ONSTART tasks default their
// working directory to the system directory, so cwd MUST NOT participate here.
const distDir = fileURLToPath(new URL('../../dist', import.meta.url));

app.get('/', async (c) => {
  try {
    const html = await readFile(path.join(distDir, 'index.html'), 'utf8');
    return c.html(html);
  } catch {
    return c.text(
      '控制台静态资源缺失：先在 web/ 下执行 npm run build（生成 dist/），再重启桥接。',
      503,
    );
  }
});

// [88 B-3] Hono serveStatic uses join(root, req.path); an absolute root is
// accepted (verified in @hono/node-server/dist/serve-static.mjs:71,87).
app.use('/assets/*', serveStatic({ root: distDir }));

/* [HARDEN 2026-11-05] 进程级容错：桥接是控制台的单点，任何未捕获异常导致
 * 退出都表现为"控制台突然失联"，而此前完全没有兜底——
 *   · unhandledRejection：记录后继续（Node 默认会在未来版本里直接退出）
 *   · uncaughtException：记录后继续（最坏情况某请求失败，但控制台仍可用）
 *   · SIGINT/SIGTERM：有序关闭（停日志落盘 → 关设备 → 退出）
 * 纪律：绝不因为单次异常而让用户失去整个控制面。 */
let logSinkStop: (() => void) | null = null;
process.on('unhandledRejection', (reason) => {
  log.error({ reason: String(reason) }, '未捕获的 Promise 拒绝（已忽略，服务继续）');
});
process.on('uncaughtException', (err) => {
  log.error({ err: String(err?.stack ?? err) }, '未捕获异常（已忽略，服务继续）');
});
for (const sig of ['SIGINT', 'SIGTERM'] as const) {
  process.on(sig, () => {
    log.info(`收到 ${sig}，开始有序关闭`);
    try { logSinkStop?.(); } catch { /* 忽略 */ }
    try { native?.rbClose(); } catch { /* 忽略 */ }
    process.exit(0);
  });
}

serve({ fetch: app.fetch, port: PORT, hostname: HOST }, (info) => {
  log.info(`桥接服务已监听 http://${HOST}:${info.port}`);
  /* [FEAT-LOGQ 2026-11-05] 驱动日志持久化：2s 增量拉取（512 条环 × 96 字符），
   * 落盘 %ProgramData%\RAMBlockCache\logs\driver-YYYYMMDD.log。
   * 旧 GET_LOG 只有 64×48，故障复盘时历史已覆盖/文案被截断。 */
  if (native) {
    const logDir = LOG_DIR;
    logSinkStop = startLogSink(native, LOG_DIR, (msg) => log.warn({ msg }, '日志落盘'));
    log.info({ logDir }, '驱动日志落盘已启用');
  }
});

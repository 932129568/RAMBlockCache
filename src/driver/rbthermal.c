/* rbthermal.c —— [THERMAL-1] SSD 温度护栏（Build 15 新功能）
 * 动机：PCIe4 盘 68C+ 热节流，标称 7GB/s 的盘持续负载常掉到 2-3GB/s；
 *       缓存此时继续全速预取=火上浇油。护栏只压预取，不碰数据路径、不加锁。
 * 触发：>=PauseC 暂停该卷预取，<=ResumeC 恢复（10C 滞回防抖）。
 *       [D6/FR-PF-03] 阈值运行期可配：Features\ThermalPauseC/ThermalResumeC
 *       （缺省 68/58；校验 30<=Resume<Pause<=100，非法保持内建值不摆动）。
 * 采样：Rb2Tick 每 5s 轮询一个最近活跃卷（StorageDeviceTemperatureProperty，
 *       经 rbattach 的 5s 有界同步发送，不在 IO 路径上）。
 *
 * 例程 IRQL 契约：RbThermalNote 由数据路径 worker（PASSIVE）调用，纯内存短
 *   循环写、无锁（按 Letter 匹配每卷槽，良性竞态只影响 LastSeen 时间戳精度）；
 *   RbThermalPrefBlocked 为纯读判定，任意 IRQL 可调（热路径零锁）；
 *   RbThermalTick / RbThermQueryC 仅 PASSIVE_LEVEL（Rb2Tick 线程 + 5s 有界
 *   同步 IOCTL，不在数据路径上）。
 */
#include "rb_common.h"
#include "rb_common2.h"

/* [FIX B2-P1-1] 编译期偏移断言。运行时 ret >= need 只能防「读完越界」，防不住
 * 「偏移定义变了但长度还够」—— 那正是本补丁前的形态（长度够、偏移错、静默读
 * 保留区）。把偏移关系钉在编译期：断言失败 = typedef 负下标 = MSVC error C2118，
 * 构建即炸。C_ASSERT 定义见 ntdef.h:216-220；本仓库任何构建都不定义 SORTPP_PASS
 * ⇒ C_ASSERT 恒为负下标实现（rb_common.h:496-497 已有连写先例）。
 * 结构来源：ntddstor.h:2636-2676（SDK 10.0.26100.0，rb_common.h:23 已 include）。 */
C_ASSERT(FIELD_OFFSET(STORAGE_TEMPERATURE_INFO, Temperature) == 2);
C_ASSERT(FIELD_OFFSET(STORAGE_TEMPERATURE_DATA_DESCRIPTOR, TemperatureInfo)
         == FIELD_OFFSET(STORAGE_TEMPERATURE_DATA_DESCRIPTOR, InfoCount) + 12);
C_ASSERT(FIELD_OFFSET(STORAGE_TEMPERATURE_DATA_DESCRIPTOR, TemperatureInfo) == 24);
/* 第一条是相对断言（防 Reserved1 区长度漂移），第二条是绝对断言（防 InfoCount
 * 之前的字段整体漂移）—— 两者覆盖面不同，刻意重复。 */
C_ASSERT(sizeof(STORAGE_TEMPERATURE_INFO) == 16);   /* 决定 need = 24 + 16 = 40 */

#define RB_THERM_PAUSE_C    68
#define RB_THERM_RESUME_C   58
#define RB_THERM_SLOTS      16

typedef struct _RB_THERM { WCHAR Letter; LONG Paused; LARGE_INTEGER LastSeen; } RB_THERM;
static RB_THERM s_Th[RB_THERM_SLOTS];
static ULONG    s_Cursor;
/* [D6/FR-PF-03] 运行期阈值（缺省内建 68/58；非法配置不摆动=保持内建值） */
static ULONG    s_PauseC = RB_THERM_PAUSE_C, s_ResumeC = RB_THERM_RESUME_C;

/* [D6/FR-PF-03] 阈值加载（Rb2ReloadFlags 尾部调用，PASSIVE）：
 * Features\ThermalPauseC / ThermalResumeC；校验 30<=Resume<Pause<=100，
 * 任一非法（含键缺失回退缺省后的组合非法）保持内建值，不半开半摆动。
 * 生效方式：Rb2ReloadFlags 有两个调用点（RbFeatInit 初始化 + REFRESH IOCTL）
 * ⇒ 改注册表后一次 refresh 即生效，不需要重载驱动。 */
VOID RbThermalReloadCfg(VOID)
{
    ULONG p = RB_THERM_PAUSE_C, r = RB_THERM_RESUME_C;
    Rb2GetDW(L"Features", L"ThermalPauseC", RB_THERM_PAUSE_C, &p);
    Rb2GetDW(L"Features", L"ThermalResumeC", RB_THERM_RESUME_C, &r);
    if (r >= 30 && p <= 100 && r < p) { s_PauseC = p; s_ResumeC = r; }
}

VOID RbThermalNote(WCHAR Letter)              /* RbFeatOnRead 热路径：一次短循环写 */
{
    ULONG i;
    if (Letter < L'A' || Letter > L'Z') return;
    for (i = 0; i < RB_THERM_SLOTS; i++) {
        if (s_Th[i].Letter == Letter) { KeQuerySystemTimePrecise(&s_Th[i].LastSeen); return; }
        if (!s_Th[i].Letter) { s_Th[i].Letter = Letter; KeQuerySystemTimePrecise(&s_Th[i].LastSeen); return; }
    }
}

BOOLEAN RbThermalPrefBlocked(WCHAR Letter)    /* 纯读判定，热路径零锁 */
{
    ULONG i;
    for (i = 0; i < RB_THERM_SLOTS; i++)
        if (s_Th[i].Letter == Letter) return s_Th[i].Paused ? TRUE : FALSE;
    return FALSE;
}

static LONG RbThermQueryC(WCHAR Letter)
{
    PRB_DEV_EXT ext; LONG c = -1000;
    UCHAR inBuf[sizeof(STORAGE_PROPERTY_QUERY)] = {0};
    UCHAR outBuf[512] = {0};
    STORAGE_PROPERTY_QUERY *q = (STORAGE_PROPERTY_QUERY *)inBuf;
    /* [FIX B2-P1-1] 改用 ntddstor.h 官方结构（rb_common.h:23 已 include，本 TU 的
     * STORAGE_PROPERTY_QUERY 与 rbattach.c 同源，编译通过即证明该头在内核构建里
     * 可用 —— 无需自写）：
     *  · 官方 STORAGE_TEMPERATURE_DATA_DESCRIPTOR.TemperatureInfo 在偏移 24；
     *    自写结构的 TemperatureInfo 落在 20（= 官方 Reserved1[1] 的低 2 字节，
     *    规范要求恒 0，且 outBuf 已预清零）⇒ 原代码恒读 0。
     *  · 官方 STORAGE_TEMPERATURE_INFO.Temperature 在描述符内偏移 26，单位是
     *    【整摄氏度】（头注释 "Signed value; in Celsius."），不是 0.1℃
     *    ⇒ 原 :84 的 /10 也是错的（68℃ 会读成 6℃，阈值永不触发）。
     *  · 0x8000 = STORAGE_TEMPERATURE_VALUE_NOT_REPORTED（未上报，是
     *    Temperature/OverThreshold/UnderThreshold/Critical/Warning 五个 SHORT
     *    的通用哨兵），必须显式判，不得依赖 RbThermalTick 的 c<=-100 兜底。
     *  · 只读 TemperatureInfo[0]：Index 从 0 起、复合值也在 0，这是本处唯一能
     *    确定语义的槽；不要改成遍历 InfoCount 求最大值（那依赖「槽 Index 与物理
     *    传感器一一对应」这个头文件未承诺的前提）。 */
    const ULONG need = (ULONG)(
        FIELD_OFFSET(STORAGE_TEMPERATURE_DATA_DESCRIPTOR, TemperatureInfo) +
        sizeof(STORAGE_TEMPERATURE_INFO));           /* = 24 + 16 = 40 */
    const ULONG kTempMinRet = (ULONG)(
        FIELD_OFFSET(STORAGE_TEMPERATURE_DATA_DESCRIPTOR, TemperatureInfo) +
        FIELD_OFFSET(STORAGE_TEMPERATURE_INFO, Temperature) +
        sizeof(SHORT));                              /* = 24 + 2 + 2 = 28 */
    STORAGE_TEMPERATURE_DATA_DESCRIPTOR *di =
        (STORAGE_TEMPERATURE_DATA_DESCRIPTOR *)outBuf;
    ULONG ret = 0;
    NTSTATUS st;

    ext = RbFindExtByLetter(Letter);          /* 带引用 */
    if (!ext) return c;
    do {
        if (ext->Removed || !ext->LowerDevice) break;
        q->PropertyId = StorageDeviceTemperatureProperty;
        q->QueryType  = PropertyStandardQuery;
        st = RbSendSyncIoctl(ext->LowerDevice, IOCTL_STORAGE_QUERY_PROPERTY,
                             inBuf, sizeof(inBuf),
                             outBuf, sizeof(outBuf), &ret);
        if (NT_SUCCESS(st) && ret >= need && di->InfoCount >= 1)
        {
            SHORT t = di->TemperatureInfo[0].Temperature;
            /* ⛔ 不用 break：本处是 do{...}while(0)，break 虽不会跳过 RbDerefExt，
             * 但极易被后人误读为「跳过了去引用」。用 if/else 表达同一语义。 */
            if ((USHORT)t == STORAGE_TEMPERATURE_VALUE_NOT_REPORTED) {
                /* 未上报：保持 c = -1000（沿用「查询失败」哨兵，让 Tick 提前返回）。
                 * 必须按无符号位模式精确比较：`t == 0x8000` 会因符号提升恒假
                 * （t 提升为 -32768，0x8000 是 int 32768）；`t < 0` 会误伤真实的
                 * 低温盘（工业级 -5℃ 是合法读数）。 */
            } else {
                c = (LONG)t;                          /* 单位：整摄氏度 */
            }
        }
        else if (NT_SUCCESS(st) && ret >= kTempMinRet && ret < need)
        {
            /* [FIX B2-P1-1] 不完整描述符必须留痕，否则「设备不合规」与「补丁写错」
             * 在运维侧无法区分（Tick 的 c<=-100 是静默 return）。
             * 判据边界是算术不是估计：kTempMinRet = 28 是 Temperature 两字节完整
             * 可读的最小 ret；ret < 28 连温度都读不全，属正常拒绝，不记日志。 */
            WCHAR dbuf[48]; WCHAR *p = dbuf;      /* 正文 <=40 + NUL = 41 ⇒ 48 够 */
            p = RbStrApp(p, L"thermal: descriptor short ret=");
            p = RbDec32(p, ret);
            p = RbStrApp(p, L" need=40");
            RbLog(2, __LINE__, 0, dbuf);          /* Level 2 = Warn；Status 保持 0 */
        }
    } while (0);
    RbDerefExt(ext);
    return c;
}

/* [FIX B2-P1-1] 观测通道：温度必须可见，否则本补丁不可验证。
 * 带符号十进制转换 —— RbDec32（rbdev.c）只接 ULONG 无符号，而温度可为负。
 * 手写而不调 RtlStringCbPrintfW：后者会拉 UCRT stdio（rbdev.c:74 /
 * rbdriver.c:1248 两处实证，内核 /NODEFAULTLIB 下 LNK2019）。 */
static WCHAR *RbThermDecSigned(WCHAR *d, LONG v)
{
    if (v < 0) { *d++ = L'-'; v = -v; }          /* v 取值域 [-1000,100]，取反安全 */
    return RbDec32(d, (ULONG)v);
}

VOID RbThermalTick(VOID)                      /* Rb2Tick 每 5 拍一次（PASSIVE） */
{
    RB_THERM *t; LARGE_INTEGER now; LONG c;

    if (RbPanicActive()) return;
    t = &s_Th[s_Cursor++ % RB_THERM_SLOTS];
    if (!t->Letter) return;
    KeQuerySystemTimePrecise(&now);
    if (now.QuadPart - t->LastSeen.QuadPart > 600000000LL) return;   /* 60s 无活跃卷跳过 */

    c = RbThermQueryC(t->Letter);
    if (c <= -100) return;                    /* 查询失败不摆动状态 */
    if (!t->Paused && c >= (LONG)s_PauseC) {
        t->Paused = 1;
        Rb2Count(14, 1);                      /* [D6] ThermalStops：暂停事件累计（恢复不计数） */
        {   /* [FIX B2-P1-1] 温度写进 Text，不塞 Status：
             * Status 会被前端 statusOf 渲染，而 0 与 0xFFFFFFFF 都返 null ⇒
             * 恰好在「0℃」（本缺陷的故障值）上静默。正文最长 37+5+1 = 43，
             * 含 NUL 44 <= RB_LOG_TEXT_MAX(48)，两条读取路径都不截断。 */
            WCHAR tbuf[48]; WCHAR *p = tbuf;
            p = RbStrApp(p, L"thermal: prefetch paused (SSD hot) c=");
            p = RbThermDecSigned(p, c);
            p = RbStrApp(p, L"C");
            RbLog(1, __LINE__, 0, tbuf);
        }
    } else if (t->Paused && c <= (LONG)s_ResumeC) {
        t->Paused = 0;
        {   /* [FIX B2-P1-1] 同上：正文最长 28+5+1 = 34，含 NUL 35。 */
            WCHAR tbuf[48]; WCHAR *p = tbuf;
            p = RbStrApp(p, L"thermal: prefetch resumed c=");
            p = RbThermDecSigned(p, c);
            p = RbStrApp(p, L"C");
            RbLog(1, __LINE__, 0, tbuf);
        }
    }
}

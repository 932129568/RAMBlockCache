#ifndef RB_V11_L2_CHECKPOINT_H
#define RB_V11_L2_CHECKPOINT_H

#ifdef RB_KERNEL_BUILD
/* 同 rb_v11_bootguard_fsm.h：非 minifilter，<fltKernel.h> 会引入 ntifs.h 与已包含
 * 的 wdm.h 在 PEPROCESS/PETHREAD/WdmlibRtlInitUnicodeStringEx 上重定义（C2371/C2375）。
 * 本头只需要 UINT8/UINT32/INT32/UINT64，ntddk.h 已提供。 */
#include <ntddk.h>
typedef UINT8  uint8_t;
typedef UINT32 uint32_t;
typedef INT32  int32_t;
typedef UINT64 uint64_t;
#else
#include <stdint.h>
#endif
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RB_V11_L2_META_MAGIC     0x324C4252u /* 'RBL2' */
#define RB_V11_L2_META_VERSION   2u
#define RB_V11_L2_SLOT_COUNT     2u

#define RB_V11_L2_FLAG_CLEAN_SHUTDOWN   0x00000001u
#define RB_V11_L2_FLAG_PERIODIC_CKPT    0x00000002u
#define RB_V11_L2_FLAG_PROACTIVE_MIRROR 0x00000004u

#pragma pack(push, 1)
typedef struct _RB_V11_L2_META_HEADER {
    uint32_t Magic;
    uint32_t Version;
    uint64_t Generation;
    uint64_t VolumeSerial;
    uint32_t TotalSlots;
    uint32_t ValidEntryCount;
    uint32_t Flags;
    uint32_t HeaderCrc32c;
    uint32_t PayloadCrc32c;
    uint32_t Reserved;
} RB_V11_L2_META_HEADER;
#pragma pack(pop)

static __inline uint32_t RbV11Crc32cCompute(uint32_t seed, const void* data, size_t len) {
    const uint8_t* p = (const uint8_t*)data;
    uint32_t crc = ~seed;
    size_t i;
    int bit;
    for (i = 0; i < len; ++i) {
        crc ^= p[i];
        for (bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0x82F63B78u & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return ~crc;
}

static __inline int RbV11ValidateMetaHeader(const RB_V11_L2_META_HEADER* hdr, uint64_t expectedVolSerial) {
    uint32_t calc;
    if (!hdr) return 0;
    if (hdr->Magic != RB_V11_L2_META_MAGIC || hdr->Version != RB_V11_L2_META_VERSION) return 0;
    if (hdr->VolumeSerial != expectedVolSerial) return 0;
    if (hdr->TotalSlots == 0 || hdr->ValidEntryCount > hdr->TotalSlots) return 0;
    calc = RbV11Crc32cCompute(0u, hdr, offsetof(RB_V11_L2_META_HEADER, HeaderCrc32c));
    return (calc == hdr->HeaderCrc32c) ? 1 : 0;
}

static __inline int RbV11SelectNewestMetaSlot(const RB_V11_L2_META_HEADER slots[RB_V11_L2_SLOT_COUNT],
                                              uint64_t expectedVolSerial) {
    int bestIdx = -1;
    uint64_t bestGen = 0;
    int i;
    for (i = 0; i < (int)RB_V11_L2_SLOT_COUNT; ++i) {
        if (RbV11ValidateMetaHeader(&slots[i], expectedVolSerial)) {
            if (bestIdx < 0 || slots[i].Generation > bestGen) {
                bestIdx = i;
                bestGen = slots[i].Generation;
            }
        }
    }
    return bestIdx;
}

#ifdef __cplusplus
}
#endif

#endif /* RB_V11_L2_CHECKPOINT_H */

#ifndef RB_V11_BOOTGUARD_FSM_H
#define RB_V11_BOOTGUARD_FSM_H

#ifdef RB_KERNEL_BUILD
#include <fltKernel.h>
typedef UINT8  uint8_t;
typedef UINT32 uint32_t;
typedef INT32  int32_t;
typedef UINT64 uint64_t;
#else
#include <stdint.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define RB_V11_BOOT_FAIL_LIMIT 3u

typedef enum _RB_V11_BOOTGUARD_DECISION {
    RB_BOOT_ALLOW_ACTIVE       = 0,
    RB_BOOT_ALLOW_UNCONFIGURED = 1,
    RB_BOOT_BYPASS_SAFE_MODE   = 2
} RB_V11_BOOTGUARD_DECISION;

typedef struct _RB_V11_BOOTGUARD_STATE {
    uint64_t BootEpoch;
    uint32_t BootFailCount;
    uint32_t HasConfiguredVolumes;
    uint32_t AttachedVolumeCount;
    uint32_t LastCleanShutdown;
    uint32_t LastCleanWithheld;
    int32_t  LastPersistExitCode;
} RB_V11_BOOTGUARD_STATE;

static __inline RB_V11_BOOTGUARD_DECISION RbV11EvaluateBootGuard(const RB_V11_BOOTGUARD_STATE* st) {
    if (!st) return RB_BOOT_BYPASS_SAFE_MODE;
    if (st->HasConfiguredVolumes == 0u) {
        return RB_BOOT_ALLOW_UNCONFIGURED;
    }
    if (st->BootFailCount >= RB_V11_BOOT_FAIL_LIMIT) {
        return RB_BOOT_BYPASS_SAFE_MODE;
    }
    if (st->LastCleanShutdown == 0u && st->LastCleanWithheld != 0u &&
        (st->BootFailCount + 1u) >= RB_V11_BOOT_FAIL_LIMIT) {
        return RB_BOOT_BYPASS_SAFE_MODE;
    }
    return RB_BOOT_ALLOW_ACTIVE;
}

#ifdef __cplusplus
}
#endif

#endif /* RB_V11_BOOTGUARD_FSM_H */

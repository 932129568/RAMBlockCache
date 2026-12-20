/* V13 private read destination. The I/O manager owns any incoming MDL.
 * A pin created here is never attached to callback data. The replacement
 * MDL for nonpaged staging memory is separate and belongs to FltMgr. */
#ifndef RBC_READ_TARGET_H
#define RBC_READ_TARGET_H

typedef struct _RB_READ_TARGET {
    PVOID Mapping;
    PMDL Owned;
} RB_READ_TARGET;

static __inline VOID RbReleaseReadTarget(RB_READ_TARGET *target, volatile LONG *pins)
{
    PMDL owned = target->Owned;
    target->Owned = NULL;
    target->Mapping = NULL;
    if (owned) {
        MmUnlockPages(owned);
        IoFreeMdl(owned);
        InterlockedDecrement(pins);
    }
}

/* Pre-read has checked UserMode and IRQL <= APC_LEVEL. Never probe a raw
 * address under a different process. An incoming MDL is only borrowed. */
static __inline BOOLEAN RbAcquireReadTarget(RB_READ_TARGET *target, PMDL incoming,
    PVOID address, ULONG length, BOOLEAN inRequestor, volatile LONG *pins)
{
    PMDL mdl = incoming;
    target->Owned = NULL;
    target->Mapping = NULL;
    if (!address || !length) return FALSE;
    if (mdl) {
        if (mdl->Next || MmGetMdlByteCount(mdl) < length) return FALSE;
    } else {
        if (!inRequestor) return FALSE;
        mdl = IoAllocateMdl(address, length, FALSE, FALSE, NULL);
        if (!mdl) return FALSE;
        __try {
            MmProbeAndLockPages(mdl, UserMode, IoWriteAccess);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            IoFreeMdl(mdl);
            return FALSE;
        }
        target->Owned = mdl;
        InterlockedIncrement(pins);
    }
    target->Mapping = MmGetSystemAddressForMdlSafe(mdl, NormalPagePriority | MdlMappingNoExecute);
    if (!target->Mapping) {
        RbReleaseReadTarget(target, pins);
        return FALSE;
    }
    return TRUE;
}
#endif

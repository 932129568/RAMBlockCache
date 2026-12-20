/* Same private read completion rule for the minifilter and ABI test host.
 * Only the I/O completion path writes the caller's mapped buffer. */
#ifndef RBC_READ_DELIVERY_H
#define RBC_READ_DELIVERY_H
#include <stddef.h>
#include <string.h>

typedef enum {
    RbDeliveryInvalid,
    RbDeliveryNoFill,
    RbDeliveryCanFill
} RB_DELIVERY_RESULT;

static __inline RB_DELIVERY_RESULT RbDeliverPrivateRead(
    void *target, const void *stage, size_t requested, size_t actual,
    int successful, int overflowWarning)
{
    if (!successful && !overflowWarning) return RbDeliveryNoFill;
    if (!target || !stage || !requested || actual > requested) return RbDeliveryInvalid;
    if (actual) memcpy(target, stage, actual);
    return successful && actual == requested ? RbDeliveryCanFill : RbDeliveryNoFill;
}
#endif

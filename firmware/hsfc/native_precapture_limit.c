/* HE* READY_MARGIN recalibration hook (Z9_PRECAPTURE_LIMIT_RECAL).
 * The former 0.5s HE* duration cap / Z9_PRECAPTURE_LIMIT path was removed. */
#include "native_precapture_limit.h"
#include "native_hsfc_policy.h"
#define FN(a,t) ((t)(uintptr_t)(a))
#define READY_MARGIN_MODE() Z9_HSFC_BACKEND_MODE_VALUE()
#define PRECAPTURE_LIMIT() (*(const volatile uint32_t*)(uintptr_t)0xa03d9d204ull)

/* Stock READY_MARGIN function (Z9 5.31/5.32, 0x40ea62dc): returns the stock
 * frame reserve (12 for ordinary settings).  The recal hook below runs before
 * the ready-gate call site adds G_LIMIT, so HE* converges to 12 + G_LIMIT = 12. */
#define Z9_VA_STOCK_READY_MARGIN 0x40ea62dcu
#define Z9_STOCK_READY_MARGIN() \
    FN(Z9_VA_STOCK_READY_MARGIN, uint32_t (*)(void))()

#if Z9_PRECAPTURE_LIMIT_RECAL
/* Z9_precapture_ready_margin - READY_MARGIN with optional G_LIMIT reduction for HE*. */
uint32_t Z9_precapture_ready_margin(void)
{
    uint32_t m = Z9_STOCK_READY_MARGIN();
    uint32_t mode = READY_MARGIN_MODE();
    if (Z9_HSFC_MODE_SUPPORTED(mode) && Z9_HSFC_BACKEND_RAW_HE_STAR_SELECTED())
        return m - PRECAPTURE_LIMIT();
    return m;
}
#endif

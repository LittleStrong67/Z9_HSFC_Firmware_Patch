#ifndef MARK3_NATIVE_PREVIEW_POLICY_H
#define MARK3_NATIVE_PREVIEW_POLICY_H
#include <stdint.h>
/* Stock preview-parameter hook, installed at 0x40eb2c48.  The kind-selection
 * helper is internal to native_preview_policy.c and not an external API. */
void m3_native_preview_parameters(uint64_t,uint32_t,uint32_t,uint64_t,uint64_t);
#endif

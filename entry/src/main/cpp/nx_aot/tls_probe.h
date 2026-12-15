// SPDX-License-Identifier: Apache-2.0
// TLS flavour probe. The S2Arm report pins static TLS on musl at
// tpidr_el0 - 272 (0x110); d2r-mobile measured the same offset on device.
// Engines must know this to lay out guest TLS blocks, so we measure it here
// instead of trusting a constant.
#ifndef NX_AOT_TLS_PROBE_H
#define NX_AOT_TLS_PROBE_H

#include <cstdint>
#include <cstddef>

namespace nx_aot {

struct TlsProbe {
    uintptr_t thread_pointer = 0;  // tpidr_el0
    uintptr_t var_address = 0;     // address of a known __thread int
    long delta = 0;                // var_address - tpidr_el0 (musl: -272)
};

inline uintptr_t ReadTpidrEl0() {
#if defined(__aarch64__)
    uintptr_t value = 0;
    asm volatile("mrs %0, tpidr_el0" : "=r"(value));
    return value;
#else
    return 0;
#endif
}

}  // namespace nx_aot

#endif  // NX_AOT_TLS_PROBE_H

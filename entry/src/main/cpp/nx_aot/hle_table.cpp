// SPDX-License-Identifier: Apache-2.0
#include "hle_table.h"

#include <cstdint>
#include <cstring>

namespace nx_aot {
namespace {

// Compiler/runtime registration hooks the guest was linked against. They do
// nothing useful on OHOS (no GLIBC unwinder registry), so they become no-ops
// instead of resolving to address 0 and crashing the guest.
void HleNoop() {}

struct HleEntry {
    const char* name;
    void* fn;
};

const HleEntry kEntries[] = {
    {"__register_frame_info", reinterpret_cast<void*>(&HleNoop)},
    {"__register_frame_info_bases", reinterpret_cast<void*>(&HleNoop)},
    {"__deregister_frame_info", reinterpret_cast<void*>(&HleNoop)},
    {"__deregister_frame_info_bases", reinterpret_cast<void*>(&HleNoop)},
    {"__at_fini", reinterpret_cast<void*>(&HleNoop)},
    {"__cxa_finalize", reinterpret_cast<void*>(&HleNoop)},
};

}  // namespace

void* HleResolve(const char* name) {
    if (name == nullptr) {
        return nullptr;
    }
    for (const auto& e : kEntries) {
        if (strcmp(e.name, name) == 0) {
            return e.fn;
        }
    }
    return nullptr;
}

}  // namespace nx_aot

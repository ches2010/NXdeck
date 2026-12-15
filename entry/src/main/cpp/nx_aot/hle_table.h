// SPDX-License-Identifier: Apache-2.0
// Minimal HLE (high level emulation) symbol table for the AOT carrier.
//
// Compatibility engines replace guest-visible host functions here: compiler
// runtime hooks today, nvn*/nn::os/libc shims once a real engine lands. The
// table is intentionally small and boring -- every entry is auditable.
#ifndef NX_AOT_HLE_TABLE_H
#define NX_AOT_HLE_TABLE_H

namespace nx_aot {

// Returns a host implementation for a guest import, or nullptr if unknown.
void* HleResolve(const char* name);

}  // namespace nx_aot

#endif  // NX_AOT_HLE_TABLE_H

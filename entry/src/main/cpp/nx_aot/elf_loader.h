// SPDX-License-Identifier: Apache-2.0
// Guest module carrier for same-ISA (aarch64) AOT modules, following the
// S2Arm / NX2Harmony reports:
//   * 16 KB segmented mapping, one permission set per segment, never RWX
//   * RELA relocations resolved against a host symbol table (HLE) or dlsym
//   * no runtime code generation: modules are loaded exactly as produced
// This is the carrier only; it ships no game code.
#ifndef NX_AOT_ELF_LOADER_H
#define NX_AOT_ELF_LOADER_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace nx_aot {

constexpr size_t kSegmentAlign = 16 * 1024;  // 16 KB carrier granularity

struct RelocStat {
    uint32_t relative = 0;
    uint32_t glob_dat = 0;
    uint32_t jump_slot = 0;
    uint32_t absolute = 0;
    uint32_t unresolved = 0;
    uint32_t skipped = 0;
};

struct Module {
    void* reserved = nullptr;   // mmap'd span base (16 KB aligned)
    intptr_t bias = 0;          // reserved - min_vaddr; guest addr = bias + vaddr
    size_t span = 0;
    uint32_t segments = 0;
    bool rwx_seen = false;
    std::string path;
    std::string soname;

    RelocStat relocs;
    const void* symtab = nullptr;
    size_t symcount = 0;
    const char* strtab = nullptr;
    size_t strsize = 0;
    std::vector<std::string> needed;
    std::vector<std::string> unresolved_names;  // first few, for HLE planning

    bool Load(const char* file_path, std::string& error);
    // Same carrier, but from an in-memory ELF image (used for build-time
    // embedded test modules that never exist as files inside the HAP).
    bool LoadImage(const uint8_t* image, size_t size, std::string& error);
    void* Symbol(const char* name) const;
    void Unload();
};

using SymbolResolver = void* (*)(const char* name, void* user);
void* DefaultResolve(const char* name, void* user);

}  // namespace nx_aot

#endif  // NX_AOT_ELF_LOADER_H

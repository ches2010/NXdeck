// SPDX-License-Identifier: Apache-2.0
#include "elf_loader.h"

#include "hle_table.h"

#include <dlfcn.h>
#include <elf.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>

namespace nx_aot {
namespace {

constexpr size_t kFallbackPage = 4096;

size_t PageSize() {
    long p = sysconf(_SC_PAGESIZE);
    return p > 0 ? (size_t)p : kFallbackPage;
}

size_t AlignDown(size_t v, size_t page) { return v & ~(page - 1); }
size_t AlignUp(size_t v, size_t page) { return (v + page - 1) & ~(page - 1); }

bool ReadAll(const char* path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return false;
    }
    f.seekg(0, std::ios::end);
    std::streamoff n = f.tellg();
    if (n <= 0) {
        return false;
    }
    out.resize((size_t)n);
    f.seekg(0, std::ios::beg);
    f.read(reinterpret_cast<char*>(out.data()), n);
    return true;
}

int SegmentProt(uint32_t flags) {
    int prot = 0;
    if ((flags & PF_R) != 0) prot |= PROT_READ;
    if ((flags & PF_W) != 0) prot |= PROT_WRITE;
    if ((flags & PF_X) != 0) prot |= PROT_EXEC;
    return prot;
}

bool IsRwx(int prot) {
    // PROT_EXEC without PROT_READ is still executable; treat any W|X as RWX.
    return (prot & PROT_WRITE) != 0 && (prot & PROT_EXEC) != 0;
}

}  // namespace

namespace {
// OHOS keeps libc out of the global symbol scope for dlopen'd objects, so a
// guest module that calls memcpy/malloc resolves to nothing via RTLD_DEFAULT.
// Keep one handle open and look there as a second chance.
void* LibcHandle() {
    static void* handle = dlopen("libc.so", RTLD_LAZY | RTLD_GLOBAL);
    return handle;
}
}  // namespace

void* DefaultResolve(const char* name, void* user) {
    (void)user;
    if (name == nullptr || name[0] == '\0') {
        return nullptr;
    }
    void* found = dlsym(RTLD_DEFAULT, name);
    if (found != nullptr) {
        return found;
    }
    found = HleResolve(name);   // emulated host functions win over the libc fallback
    if (found != nullptr) {
        return found;
    }
    void* libc = LibcHandle();
    if (libc != nullptr) {
        found = dlsym(libc, name);
    }
    return found;
}

bool Module::Load(const char* file_path, std::string& error) {
    if (file_path == nullptr) {
        error = "null path";
        return false;
    }
    std::vector<uint8_t> file;
    if (!ReadAll(file_path, file)) {
        error = "cannot read module file";
        return false;
    }
    std::string label(file_path);
    bool ok = LoadImage(file.data(), file.size(), error);
    if (ok) {
        path = label;
    }
    return ok;
}

bool Module::LoadImage(const uint8_t* image, size_t size, std::string& error) {
    Unload();
    segments = 0;
    relocs = RelocStat{};
    needed.clear();
    soname.clear();
    unresolved_names.clear();

    if (image == nullptr || size < sizeof(Elf64_Ehdr)) {
        error = "image too small";
        return false;
    }
    std::vector<uint8_t> file(image, image + size);
    const auto* eh = reinterpret_cast<const Elf64_Ehdr*>(file.data());
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0) {
        error = "bad ELF magic";
        return false;
    }
    if (eh->e_ident[EI_CLASS] != ELFCLASS64 || eh->e_machine != EM_AARCH64) {
        error = "module is not aarch64 ELF64";
        return false;
    }
    if (eh->e_type != ET_DYN) {
        error = "module is not ET_DYN (shared object)";
        return false;
    }

    const size_t page = PageSize();
    size_t minva = SIZE_MAX;
    size_t maxva = 0;
    for (int i = 0; i < eh->e_phnum; ++i) {
        const auto* ph = reinterpret_cast<const Elf64_Phdr*>(
            file.data() + eh->e_phoff + (size_t)i * eh->e_phentsize);
        if (ph->p_type != PT_LOAD) {
            continue;
        }
        size_t start = AlignDown((size_t)ph->p_vaddr, page);
        size_t end = AlignUp((size_t)ph->p_vaddr + (size_t)ph->p_memsz, page);
        if (start < minva) minva = start;
        if (end > maxva) maxva = end;
    }
    if (minva == SIZE_MAX || maxva <= minva) {
        error = "no PT_LOAD segments";
        return false;
    }
    span = maxva - minva;

    // One reservation, writable while we copy: never MAP_FIXED per segment,
    // because small modules put several segments inside the same page and a
    // second mapping would wipe the first one's bytes.
    reserved = mmap(nullptr, span, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reserved == MAP_FAILED) {
        reserved = nullptr;
        error = "cannot reserve address span";
        return false;
    }
    bias = (intptr_t)reserved - (intptr_t)minva;

    std::map<uintptr_t, int> page_prot;
    for (int i = 0; i < eh->e_phnum; ++i) {
        const auto* ph = reinterpret_cast<const Elf64_Phdr*>(
            file.data() + eh->e_phoff + (size_t)i * eh->e_phentsize);
        if (ph->p_type != PT_LOAD) {
            continue;
        }
        if ((size_t)ph->p_offset + (size_t)ph->p_filesz > file.size()) {
            error = "segment exceeds file size";
            Unload();
            return false;
        }
        uintptr_t dst = (uintptr_t)(bias + (intptr_t)ph->p_vaddr);
        if (ph->p_filesz > 0) {
            memcpy((void*)dst, file.data() + ph->p_offset, (size_t)ph->p_filesz);
        }
        if (ph->p_memsz > ph->p_filesz) {
            memset((void*)(dst + ph->p_filesz), 0, (size_t)(ph->p_memsz - ph->p_filesz));
        }
        const int prot = SegmentProt(ph->p_flags);
        uintptr_t start = (uintptr_t)AlignDown((size_t)dst, page);
        uintptr_t end = (uintptr_t)AlignUp((size_t)dst + (size_t)ph->p_memsz, page);
        for (uintptr_t a = start; a < end; a += page) {
            page_prot[a] |= prot;
        }
        segments++;
    }

    // Apply permissions page by page; a page shared by text and data would
    // become RWX, which the carrier reports instead of silently allowing it.
    for (const auto& entry : page_prot) {
        int prot = entry.second;
        if (prot == 0) {
            prot = PROT_READ;
        }
        if (IsRwx(prot)) {
            rwx_seen = true;
        }
        if (mprotect((void*)entry.first, page, prot) != 0) {
            error = "mprotect failed (W^X enforcement)";
            Unload();
            return false;
        }
    }

    const Elf64_Phdr* dynph = nullptr;
    for (int i = 0; i < eh->e_phnum; ++i) {
        const auto* ph = reinterpret_cast<const Elf64_Phdr*>(
            file.data() + eh->e_phoff + (size_t)i * eh->e_phentsize);
        if (ph->p_type == PT_DYNAMIC) {
            dynph = ph;
            break;
        }
    }
    if (dynph == nullptr) {
        error = "no PT_DYNAMIC";
        Unload();
        return false;
    }
    const auto* dyn = reinterpret_cast<const Elf64_Dyn*>(
        (uintptr_t)(bias + (intptr_t)dynph->p_vaddr));
    const size_t dyn_count = (size_t)dynph->p_memsz / sizeof(Elf64_Dyn);

    uintptr_t rela_off = 0;
    size_t rela_sz = 0;
    uintptr_t jmprel_off = 0;
    size_t jmprel_sz = 0;
    uintptr_t symtab_off = 0;
    uintptr_t strtab_off = 0;
    uintptr_t hash_off = 0;
    size_t syment = sizeof(Elf64_Sym);
    std::vector<size_t> needed_offsets;
    uintptr_t soname_off = 0;

    for (size_t i = 0; i < dyn_count; ++i) {
        switch (dyn[i].d_tag) {
            case DT_NEEDED: needed_offsets.push_back((size_t)dyn[i].d_un.d_val); break;
            case DT_SONAME: soname_off = dyn[i].d_un.d_ptr; break;
            case DT_SYMTAB: symtab_off = dyn[i].d_un.d_ptr; break;
            case DT_STRTAB: strtab_off = dyn[i].d_un.d_ptr; break;
            case DT_STRSZ: strsize = (size_t)dyn[i].d_un.d_val; break;
            case DT_SYMENT: syment = (size_t)dyn[i].d_un.d_val; break;
            case DT_RELA: rela_off = dyn[i].d_un.d_ptr; break;
            case DT_RELASZ: rela_sz = (size_t)dyn[i].d_un.d_val; break;
            case DT_JMPREL: jmprel_off = dyn[i].d_un.d_ptr; break;
            case DT_PLTRELSZ: jmprel_sz = (size_t)dyn[i].d_un.d_val; break;
            case DT_HASH: hash_off = dyn[i].d_un.d_ptr; break;
            default: break;
        }
    }
    if (strtab_off != 0) {
        strtab = (const char*)(bias + (intptr_t)strtab_off);
    }
    if (symtab_off != 0) {
        symtab = (const void*)(bias + (intptr_t)symtab_off);
    }
    if (soname_off != 0 && strtab != nullptr) {
        soname = std::string(strtab + soname_off);
    }
    for (size_t off : needed_offsets) {
        if (strtab != nullptr) {
            needed.push_back(std::string(strtab + off));
        }
    }
    if (hash_off != 0) {
        // DT_HASH: nbucket, nchain -- nchain is the symbol count.
        const auto* hash = reinterpret_cast<const uint32_t*>((uintptr_t)(bias + (intptr_t)hash_off));
        symcount = (size_t)hash[1];
    } else if (symtab != nullptr && strtab != nullptr && syment > 0 &&
               (uintptr_t)strtab > (uintptr_t)symtab) {
        // GNU_HASH only: symtab usually precedes strtab in the same segment.
        symcount = ((uintptr_t)strtab - (uintptr_t)symtab) / syment;
        if (symcount > 8192) {
            symcount = 8192;
        }
    }

    auto resolve = [&](uint32_t sym_index) -> void* {
        if (sym_index == 0 || symtab == nullptr || strtab == nullptr || sym_index >= symcount) {
            return nullptr;
        }
        const auto* syms = reinterpret_cast<const Elf64_Sym*>(symtab);
        const char* name = strtab + syms[sym_index].st_name;
        if (name == nullptr || name[0] == '\0') {
            return nullptr;
        }
        void* local = Symbol(name);
        if (local != nullptr) {
            return local;
        }
        void* external = DefaultResolve(name, nullptr);
        if (external == nullptr && unresolved_names.size() < 8) {
            unresolved_names.push_back(std::string(name));
        }
        return external;
    };

    auto apply = [&](uintptr_t off, size_t sz) {
        if (off == 0 || sz == 0) {
            return;
        }
        const auto* table = reinterpret_cast<const Elf64_Rela*>((uintptr_t)(bias + (intptr_t)off));
        const size_t count = sz / sizeof(Elf64_Rela);
        for (size_t i = 0; i < count; ++i) {
            const uint32_t type = (uint32_t)ELF64_R_TYPE(table[i].r_info);
            const uint32_t sym = (uint32_t)ELF64_R_SYM(table[i].r_info);
            auto* where = reinterpret_cast<uintptr_t*>((uintptr_t)(bias + (intptr_t)table[i].r_offset));
            switch (type) {
                case R_AARCH64_RELATIVE:
                    *where = (uintptr_t)(bias + (intptr_t)table[i].r_addend);
                    relocs.relative++;
                    break;
                case R_AARCH64_GLOB_DAT:
                case R_AARCH64_JUMP_SLOT: {
                    void* target = resolve(sym);
                    if (target == nullptr) {
                        relocs.unresolved++;
                    }
                    *where = (uintptr_t)target;
                    if (type == R_AARCH64_GLOB_DAT) {
                        relocs.glob_dat++;
                    } else {
                        relocs.jump_slot++;
                    }
                    break;
                }
                case R_AARCH64_ABS64:
                    *where = (uintptr_t)(bias + (intptr_t)table[i].r_addend);
                    relocs.absolute++;
                    break;
                case R_AARCH64_NONE:
                    break;
                default:
                    relocs.skipped++;
                    break;
            }
        }
    };
    apply(rela_off, rela_sz);
    apply(jmprel_off, jmprel_sz);
    return true;
}

void* Module::Symbol(const char* name) const {
    if (symtab == nullptr || strtab == nullptr || name == nullptr || symcount == 0) {
        return nullptr;
    }
    const auto* syms = reinterpret_cast<const Elf64_Sym*>(symtab);
    for (size_t i = 0; i < symcount; ++i) {
        if (syms[i].st_shndx == SHN_UNDEF || syms[i].st_name == 0) {
            continue;
        }
        if (strcmp(strtab + syms[i].st_name, name) == 0) {
            return (void*)(bias + (intptr_t)syms[i].st_value);
        }
    }
    return nullptr;
}

void Module::Unload() {
    if (reserved != nullptr) {
        munmap(reserved, span);
        reserved = nullptr;
    }
    bias = 0;
    span = 0;
    segments = 0;
    symtab = nullptr;
    strtab = nullptr;
    symcount = 0;
    strsize = 0;
    soname.clear();
    needed.clear();
    unresolved_names.clear();
    relocs = RelocStat{};
}

}  // namespace nx_aot

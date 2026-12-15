// SPDX-License-Identifier: Apache-2.0
#include "elf_loader.h"

#include <dlfcn.h>
#include <elf.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <fstream>

namespace nx_aot {
namespace {

inline size_t AlignDown(size_t v) { return v & ~(kSegmentAlign - 1); }
inline size_t AlignUp(size_t v) { return (v + kSegmentAlign - 1) & ~(kSegmentAlign - 1); }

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

const Elf64_Phdr* FindPhdr(const Elf64_Ehdr* eh, const uint8_t* data, uint32_t type) {
    for (int i = 0; i < eh->e_phnum; ++i) {
        const auto* ph = reinterpret_cast<const Elf64_Phdr*>(
            data + eh->e_phoff + (size_t)i * eh->e_phentsize);
        if (ph->p_type == type) {
            return ph;
        }
    }
    return nullptr;
}

}  // namespace

void* DefaultResolve(const char* name, void* user) {
    (void)user;
    if (name == nullptr || name[0] == '\0') {
        return nullptr;
    }
    return dlsym(RTLD_DEFAULT, name);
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
    path = file_path;
    bool ok = LoadImage(file.data(), file.size(), error);
    if (!ok) {
        path.clear();
    }
    return ok;
}

bool Module::LoadImage(const uint8_t* image, size_t size, std::string& error) {
    if (image == nullptr || size < sizeof(Elf64_Ehdr)) {
        error = "image too small";
        return false;
    }
    std::vector<uint8_t> file(image, image + size);
    if (file.size() < sizeof(Elf64_Ehdr)) {
        error = "file smaller than ELF header";
        return false;
    }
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

    // --- virtual span -------------------------------------------------------
    size_t minva = SIZE_MAX;
    size_t maxva = 0;
    for (int i = 0; i < eh->e_phnum; ++i) {
        const auto* ph = reinterpret_cast<const Elf64_Phdr*>(
            file.data() + eh->e_phoff + (size_t)i * eh->e_phentsize);
        if (ph->p_type != PT_LOAD) {
            continue;
        }
        size_t start = AlignDown((size_t)ph->p_vaddr);
        size_t end = AlignUp((size_t)ph->p_vaddr + (size_t)ph->p_memsz);
        if (start < minva) {
            minva = start;
        }
        if (end > maxva) {
            maxva = end;
        }
    }
    if (minva == SIZE_MAX || maxva <= minva) {
        error = "no PT_LOAD segments";
        return false;
    }
    span = maxva - minva;
    reserved = mmap(nullptr, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reserved == MAP_FAILED) {
        reserved = nullptr;
        error = "cannot reserve address span";
        return false;
    }
    bias = (intptr_t)reserved - (intptr_t)minva;

    // --- segment contents (RW first, permissions applied afterwards) --------
    struct SegRange {
        uintptr_t start;
        size_t len;
        int prot;
    };
    std::vector<SegRange> ranges;
    for (int i = 0; i < eh->e_phnum; ++i) {
        const auto* ph = reinterpret_cast<const Elf64_Phdr*>(
            file.data() + eh->e_phoff + (size_t)i * eh->e_phentsize);
        if (ph->p_type != PT_LOAD) {
            continue;
        }
        uintptr_t dst = (uintptr_t)(bias + (intptr_t)ph->p_vaddr);
        uintptr_t start = dst & ~(uintptr_t)(kSegmentAlign - 1);
        size_t len = AlignUp(dst + (size_t)ph->p_memsz) - start;
        void* got = mmap((void*)start, len, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
        if (got == MAP_FAILED) {
            error = "cannot map segment";
            Unload();
            return false;
        }
        if (ph->p_filesz > 0) {
            memcpy((void*)dst, file.data() + ph->p_offset, (size_t)ph->p_filesz);
        }
        if (ph->p_memsz > ph->p_filesz) {
            memset((void*)(dst + ph->p_filesz), 0, (size_t)(ph->p_memsz - ph->p_filesz));
        }
        int prot = 0;
        if ((ph->p_flags & PF_R) != 0) {
            prot |= PROT_READ;
        }
        if ((ph->p_flags & PF_W) != 0) {
            prot |= PROT_WRITE;
        }
        if ((ph->p_flags & PF_X) != 0) {
            prot |= PROT_EXEC;
        }
        if ((prot & PROT_WRITE) != 0 && (prot & PROT_EXEC) != 0) {
            rwx_seen = true;
        }
        ranges.push_back({start, len, prot});
        segments++;
    }
    for (const auto& r : ranges) {
        if (mprotect((void*)r.start, r.len, r.prot) != 0) {
            error = "mprotect failed (W^X enforcement)";
            Unload();
            return false;
        }
    }

    // --- dynamic section ----------------------------------------------------
    const Elf64_Phdr* dynph = FindPhdr(eh, file.data(), PT_DYNAMIC);
    if (dynph == nullptr) {
        error = "no PT_DYNAMIC";
        Unload();
        return false;
    }
    const auto* dyn = reinterpret_cast<const Elf64_Dyn*>((uintptr_t)(bias + (intptr_t)dynph->p_vaddr));
    uintptr_t rela_off = 0;
    size_t rela_sz = 0;
    uintptr_t jmprel_off = 0;
    size_t jmprel_sz = 0;
    uintptr_t symtab_off = 0;
    uintptr_t strtab_off = 0;
    size_t syment = sizeof(Elf64_Sym);
    for (size_t i = 0; i < dynph->p_memsz / sizeof(Elf64_Dyn); ++i) {
        switch (dyn[i].d_tag) {
            case DT_NEEDED:
                if (strtab_off != 0) {
                    needed.push_back(std::string((const char*)(bias + (intptr_t)strtab_off + dyn[i].d_un.d_val)));
                } else {
                    needed.push_back("?");
                }
                break;
            case DT_SONAME:
                soname = "pending";
                break;
            case DT_SYMTAB: symtab_off = dyn[i].d_un.d_ptr; break;
            case DT_STRTAB: strtab_off = dyn[i].d_un.d_ptr; break;
            case DT_STRSZ: strsize = (size_t)dyn[i].d_un.d_val; break;
            case DT_SYMENT: syment = (size_t)dyn[i].d_un.d_val; break;
            case DT_RELA: rela_off = dyn[i].d_un.d_ptr; break;
            case DT_RELASZ: rela_sz = (size_t)dyn[i].d_un.d_val; break;
            case DT_JMPREL: jmprel_off = dyn[i].d_un.d_ptr; break;
            case DT_PLTRELSZ: jmprel_sz = (size_t)dyn[i].d_un.d_val; break;
            default: break;
        }
    }
    // DT_NEEDED names can appear before DT_STRTAB; resolve them in a second pass.
    if (!needed.empty()) {
        size_t idx = 0;
        for (size_t i = 0; i < dynph->p_memsz / sizeof(Elf64_Dyn) && idx < needed.size(); ++i) {
            if (dyn[i].d_tag == DT_NEEDED && strtab_off != 0) {
                needed[idx] = std::string((const char*)(bias + (intptr_t)strtab_off + dyn[i].d_un.d_val));
                idx++;
            }
        }
    }
    if (strtab_off != 0) {
        strtab = (const char*)(bias + (intptr_t)strtab_off);
    }
    if (symtab_off != 0) {
        symtab = (const void*)(bias + (intptr_t)symtab_off);
    }
    if (symtab != nullptr && strtab != nullptr && (uintptr_t)strtab > (uintptr_t)symtab && syment > 0) {
        symcount = ((uintptr_t)strtab - (uintptr_t)symtab) / syment;
    }

    // --- relocations --------------------------------------------------------
    auto resolve = [&](uint32_t sym_index) -> void* {
        if (sym_index == 0 || symtab == nullptr || strtab == nullptr) {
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
        return DefaultResolve(name, nullptr);
    };

    auto apply = [&](uintptr_t off, size_t sz) {
        if (off == 0 || sz == 0) {
            return;
        }
        const auto* table = reinterpret_cast<const Elf64_Rela*>((uintptr_t)(bias + (intptr_t)off));
        size_t count = sz / sizeof(Elf64_Rela);
        for (size_t i = 0; i < count; ++i) {
            uint32_t type = (uint32_t)ELF64_R_TYPE(table[i].r_info);
            uint32_t sym = (uint32_t)ELF64_R_SYM(table[i].r_info);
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
        const char* sym_name = strtab + syms[i].st_name;
        if (strcmp(sym_name, name) == 0) {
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
    symtab = nullptr;
    strtab = nullptr;
    symcount = 0;
}

}  // namespace nx_aot

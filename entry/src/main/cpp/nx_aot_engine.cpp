// SPDX-License-Identifier: Apache-2.0
// "aottest" reference engine: exercises the AOT carrier end to end
// (16 KB segmented mapping, no RWX, RELA relocation, musl TLS probe) on a
// self-authored guest module. It renders nothing and contains no game code --
// it exists so the carrier can be validated on device before a real
// compatibility engine is plugged in.
#include "nx_engine_api.h"

#include <dlfcn.h>
#include <hilog/log.h>
#include <sys/stat.h>

#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

#include "guest_module_blob.h"
#include "nx_aot/elf_loader.h"
#include "nx_aot/tls_probe.h"

extern "C" const NxEngineApi* nx_engine_get_api(void);

static std::string g_log_path;
static nx_aot::Module g_module;
static bool g_loaded = false;
static int g_answer = -1;
static int g_sum = -1;
static long g_tls_delta = 0;
static bool g_tls_static = false;
static uint32_t g_segments = 0;
static uint32_t g_relocs = 0;
static bool g_rwx = false;
static std::string g_load_error;

// One thread-local marker: comparing its address with tpidr_el0 gives the
// static TLS layout this libc uses (musl on OHOS reports -272 / 0x110).
static __thread int g_tls_marker;

static void alog(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    OH_LOG_INFO(LOG_APP, "aottest: %{public}s", buf);
    if (g_log_path.empty()) {
        return;
    }
    FILE* f = fopen(g_log_path.c_str(), "a");
    if (f == nullptr) {
        return;
    }
    fprintf(f, "%s\n", buf);
    fclose(f);
}

static std::string OwnDirectory() {
    Dl_info info;
    if (dladdr(reinterpret_cast<void*>(nx_engine_get_api), &info) == 0 || info.dli_fname == nullptr) {
        return std::string();
    }
    std::string self(info.dli_fname);
    size_t slash = self.find_last_of('/');
    if (slash == std::string::npos) {
        return std::string(".");
    }
    return self.substr(0, slash);
}

static void ProbeTls() {
    nx_aot::TlsProbe probe;
    probe.thread_pointer = nx_aot::ReadTpidrEl0();
    probe.var_address = reinterpret_cast<uintptr_t>(&g_tls_marker);
    probe.delta = static_cast<long>(probe.var_address - probe.thread_pointer);
    g_tls_delta = probe.delta;
    // A dlopen'd module gets a *dynamic* TLS block, far away from tpidr_el0;
    // only code linked into the main executable can measure the static offset
    // (-272 on musl). Label it instead of reporting a meaningless number.
    g_tls_static = probe.delta < 0 && probe.delta > -65536;
    alog("tls tpidr_el0=0x%lx var=0x%lx delta=%ld kind=%s",
         (unsigned long)probe.thread_pointer, (unsigned long)probe.var_address, probe.delta,
         g_tls_static ? "static" : "dynamic(dlopen module; static offset needs main-exe code)");
}

static bool SelfTest() {
    std::string error;
    std::string origin;
    bool loaded = false;
    if (kNxGuestModuleSize > 0) {
        // Preferred path: the test module is embedded at build time, so nothing
        // has to exist under the app's filesystem (HAP libs are not real files).
        loaded = g_module.LoadImage(kNxGuestModule, kNxGuestModuleSize, error);
        g_module.path = "<embedded>";
        origin = "embedded";
    } else {
        std::string dir = OwnDirectory();
        if (dir.empty()) {
            g_load_error = "cannot locate own module directory";
            alog("selftest failed: %s", g_load_error.c_str());
            return false;
        }
        std::string path = dir + "/libnxguesttest.so";
        loaded = g_module.Load(path.c_str(), error);
        origin = path;
    }
    if (!loaded) {
        g_load_error = error;
        alog("selftest load failed (%s): %s", origin.c_str(), error.c_str());
        return false;
    }
    g_segments = g_module.segments;
    g_relocs = g_module.relocs.relative + g_module.relocs.glob_dat + g_module.relocs.jump_slot +
               g_module.relocs.absolute;
    g_rwx = g_module.rwx_seen;
    alog("carrier loaded origin=%s segments=%u span=%zu syms=%zu relocs(rel=%u glob=%u jmp=%u abs=%u skipped=%u unresolved=%u) rwx=%d",
         origin.c_str(), g_module.segments, g_module.span, g_module.symcount, g_module.relocs.relative,
         g_module.relocs.glob_dat, g_module.relocs.jump_slot, g_module.relocs.absolute,
         g_module.relocs.skipped, g_module.relocs.unresolved, g_rwx ? 1 : 0);
    if (!g_module.unresolved_names.empty()) {
        std::string names;
        for (const auto& n : g_module.unresolved_names) {
            if (!names.empty()) names += ",";
            names += n;
        }
        alog("carrier unresolved: %s", names.c_str());
    }
    if (!g_module.soname.empty()) {
        alog("carrier soname=%s needed=%zu", g_module.soname.c_str(), g_module.needed.size());
    }
    if (g_rwx) {
        g_load_error = "carrier produced a writable+executable page";
        return false;
    }

    auto answer = reinterpret_cast<int (*)(void)>(g_module.Symbol("guest_answer"));
    auto sum = reinterpret_cast<int (*)(int)>(g_module.Symbol("guest_sum"));
    if (answer == nullptr || sum == nullptr) {
        g_load_error = "guest symbols not found after relocation";
        alog("selftest failed: %s", g_load_error.c_str());
        return false;
    }
    g_answer = answer();
    g_sum = sum(10);
    alog("guest call guest_answer()=%d guest_sum(10)=%d", g_answer, g_sum);
    if (g_answer != 42 || g_sum != 55) {
        g_load_error = "guest call returned unexpected values";
        return false;
    }
    g_loaded = true;
    return true;
}

static int aot_init(const NxEngineConfig* config) {
    if (config != nullptr && config->files_root != nullptr) {
        std::string dir = std::string(config->files_root) + "/logs";
        ::mkdir(dir.c_str(), 0755);
        g_log_path = dir + "/aot.log";
    }
    alog("init abi=%u", config != nullptr ? config->abi_version : 0u);
    ProbeTls();
    return SelfTest() ? NX_OK : NX_ERR_ENGINE;
}

static int aot_start(const NxSessionConfig* session, void* native_window) {
    (void)native_window;
    alog("start title=%s (aottest has no renderer; carrier self-test only)",
         session != nullptr && session->title_id != nullptr ? session->title_id : "?");
    return g_loaded ? NX_OK : NX_ERR_ENGINE;
}

static int aot_stop(void) {
    alog("stop");
    return NX_OK;
}

static void aot_shutdown(void) {
    if (g_loaded) {
        g_module.Unload();
        g_loaded = false;
    }
    alog("shutdown");
}

static const char* aot_version(void) {
    return "aottest 0.1.0";
}

extern "C" const char* nx_engine_stats(void) {
    static char buf[512];
    snprintf(buf, sizeof(buf),
             "{\"engine\":\"aottest\",\"segments\":%u,\"relocs\":%u,\"tlsDelta\":%ld,"
             "\"tlsStatic\":%s,\"guest\":%d,\"rwx\":%s,\"loaded\":%s}",
             g_segments, g_relocs, g_tls_delta, g_tls_static ? "true" : "false", g_answer,
             g_rwx ? "true" : "false", g_loaded ? "true" : "false");
    return buf;
}

static const NxEngineApi g_api = {
    NX_ENGINE_ABI_VERSION,
    aot_init,
    aot_start,
    aot_stop,
    aot_shutdown,
    aot_version
};

extern "C" const NxEngineApi* nx_engine_get_api(void) {
    return &g_api;
}

extern "C" const char* nx_engine_ids(void) {
    return "aottest";
}

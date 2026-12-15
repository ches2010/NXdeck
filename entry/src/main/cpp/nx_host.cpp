// SPDX-License-Identifier: Apache-2.0
// Host: locates the compatibility engine (with optional per-engine routing),
// validates its ABI and forwards session control. With no engine present the
// shell still builds and runs, reporting NX_ERR_NO_ENGINE / NX_ERR_ENGINE_MATCH.
#include "nx_host.h"

#include <dlfcn.h>
#include <chrono>
#include <cstdio>
#include <unistd.h>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

#include <hilog/log.h>
#include <native_window/external_window.h>

#include "nx_engine_api.h"

static const NxEngineApi* g_api = nullptr;
static std::string g_engine_name;
static std::string g_files_root;
static std::string g_cache_root;
static void* g_engine_handle = nullptr;

static const char* kCandidates[] = {
    "libS2AEngine.so",
    "libnxengine.so",
    "libnxvkengine.so",
    "libnxnaotengine.so"
};

static const NxEngineApi* resolve_engine(const char* engine_id) {
    for (const char* name : kCandidates) {
        void* handle = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        if (handle == nullptr) {
            continue;
        }
        NxGetEngineApiFn getApi = reinterpret_cast<NxGetEngineApiFn>(dlsym(handle, "nx_engine_get_api"));
        if (getApi == nullptr) {
            dlclose(handle);
            continue;
        }
        const NxEngineApi* api = getApi();
        if (api == nullptr || api->abi_version != NX_ENGINE_ABI_VERSION) {
            dlclose(handle);
            continue;
        }
        if (engine_id != nullptr && engine_id[0] != '\0') {
            const char* (*idsFn)(void) = reinterpret_cast<const char* (*)(void)>(dlsym(handle, "nx_engine_ids"));
            if (idsFn != nullptr) {
                const char* ids = idsFn();
                if (ids == nullptr || strstr(ids, engine_id) == nullptr) {
                    dlclose(handle);
                    continue;
                }
            }
        }
        g_api = api;
        g_engine_handle = handle;
        g_engine_name = name;
        OH_LOG_INFO(LOG_APP, "nxhost: engine %{public}s selected", name);
        return api;
    }
    return nullptr;
}

void nx_configure(const char* files_root, const char* cache_root) {
    if (files_root != nullptr) {
        g_files_root = files_root;
    }
    if (cache_root != nullptr) {
        g_cache_root = cache_root;
    }
}

static std::string json_escape(const char* text) {
    if (text == nullptr) {
        return std::string();
    }
    std::string out;
    for (const char* p = text; *p != '\0'; ++p) {
        unsigned char ch = (unsigned char)(*p);
        if (ch == '"' || ch == '\\') {
            out.push_back('\\');
            out.push_back((char)ch);
        } else if (ch < 0x20) {
            char buf[8];
            snprintf(buf, sizeof(buf), "\\u%04x", (unsigned)ch);
            out += buf;
        } else {
            out.push_back((char)ch);
        }
    }
    return out;
}

/* Reports every loadable candidate, not just the first one: with routing the
 * shell can hold several engines at once (demo + graphics + real backend). */
std::string nx_engine_info_json() {
    std::string firstName = "none";
    std::string firstVersion;
    uint32_t firstAbi = 0;
    bool present = false;
    bool firstEntry = true;
    std::ostringstream engines;
    for (const char* name : kCandidates) {
        void* handle = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        if (handle == nullptr) {
            continue;
        }
        NxGetEngineApiFn getApi = reinterpret_cast<NxGetEngineApiFn>(dlsym(handle, "nx_engine_get_api"));
        const NxEngineApi* api = getApi != nullptr ? getApi() : nullptr;
        if (api == nullptr || api->abi_version != NX_ENGINE_ABI_VERSION) {
            dlclose(handle);
            continue;
        }
        const char* (*idsFn)(void) = reinterpret_cast<const char* (*)(void)>(dlsym(handle, "nx_engine_ids"));
        std::string ids = (idsFn != nullptr && idsFn() != nullptr) ? std::string(idsFn()) : std::string();
        std::string ver = api->version != nullptr ? std::string(api->version()) : std::string();
        if (!firstEntry) {
            engines << ",";
        }
        firstEntry = false;
        engines << "{\"name\":\"" << json_escape(name) << "\",\"id\":\"" << json_escape(ids.c_str())
                << "\",\"version\":\"" << json_escape(ver.c_str()) << "\",\"abi\":" << api->abi_version << "}";
        if (!present) {
            present = true;
            firstName = name;
            firstVersion = ver;
            firstAbi = api->abi_version;
        }
        dlclose(handle);
    }
    std::ostringstream out;
    out << "{\"present\":" << (present ? "true" : "false")
        << ",\"name\":\"" << json_escape(firstName.c_str()) << "\""
        << ",\"version\":\"" << json_escape(firstVersion.c_str()) << "\""
        << ",\"abi\":" << firstAbi
        << ",\"engines\":[" << engines.str() << "]}";
    return out.str();
}

int nx_start(const char* title_id, const char* surface_id, const char* engine_id) {
    if (title_id == nullptr || surface_id == nullptr) {
        return NX_ERR_BAD_ARGS;
    }
    const NxEngineApi* api = resolve_engine(engine_id);
    if (api == nullptr) {
        return (engine_id != nullptr && engine_id[0] != '\0') ? NX_ERR_ENGINE_MATCH : NX_ERR_NO_ENGINE;
    }
    uint64_t id = strtoull(surface_id, nullptr, 10);
    OHNativeWindow* window = nullptr;
    int ret = OH_NativeWindow_CreateNativeWindowFromSurfaceId(id, &window);
    if (ret != 0 || window == nullptr) {
        OH_LOG_ERROR(LOG_APP, "CreateNativeWindowFromSurfaceId failed: %{public}d", ret);
        return NX_ERR_SURFACE;
    }
    NxEngineConfig config;
    config.files_root = g_files_root.c_str();
    config.cache_root = g_cache_root.c_str();
    config.abi_version = NX_ENGINE_ABI_VERSION;
    if (api->init != nullptr && api->init(&config) != 0) {
        return NX_ERR_ENGINE;
    }
    NxSessionConfig session;
    session.title_id = title_id;
    static std::string game_root;
    game_root = g_files_root + "/games/" + title_id;
    session.game_root = game_root.c_str();
    session.width = 0;
    session.height = 0;
    if (api->start(&session, window) != 0) {
        return NX_ERR_ENGINE;
    }
    return 0;
}

static long nx_read_rss_kb() {
    FILE* f = fopen("/proc/self/statm", "r");
    if (f == nullptr) {
        return -1;
    }
    long totalPages = 0;
    long residentPages = 0;
    long kb = -1;
    if (fscanf(f, "%ld %ld", &totalPages, &residentPages) == 2) {
        long page = sysconf(_SC_PAGESIZE);
        if (page > 0) {
            kb = residentPages * page / 1024;
        }
    }
    fclose(f);
    return kb;
}

/* Forwards the engine's optional nx_engine_stats() JSON and appends process
 * RSS so one call covers both sides of the performance question. */
std::string nx_engine_stats_json() {
    std::string body;
    if (g_engine_handle != nullptr) {
        const char* (*statsFn)(void) =
            reinterpret_cast<const char* (*)(void)>(dlsym(g_engine_handle, "nx_engine_stats"));
        if (statsFn != nullptr) {
            const char* text = statsFn();
            if (text != nullptr) {
                body = text;
            }
        }
    }
    std::ostringstream out;
    if (body.size() < 2 || body.back() != '}') {
        out << "{\"rssKb\":" << nx_read_rss_kb() << "}";
        return out.str();
    }
    body.pop_back(); /* drop closing brace */
    if (body.back() != '{') {
        out << body << ",";
    } else {
        out << body;
    }
    out << "\"rssKb\":" << nx_read_rss_kb() << "}";
    return out.str();
}

/* Proves an engine can be brought up and torn down without creating a
 * session: catches missing .so, ABI mismatch, driver/Vulkan init failures
 * right from the library UI instead of on first launch. */
std::string nx_probe_engine_json(const char* engine_id) {
    const NxEngineApi* api = resolve_engine(engine_id);
    if (api == nullptr) {
        return std::string("{\"ok\":false,\"reason\":\"no_engine\"}");
    }
    NxEngineConfig config;
    config.files_root = g_files_root.c_str();
    config.cache_root = g_cache_root.c_str();
    config.abi_version = NX_ENGINE_ABI_VERSION;
    auto t0 = std::chrono::steady_clock::now();
    int rc = api->init != nullptr ? api->init(&config) : 0;
    long ms = (long)std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::ostringstream out;
    if (rc != 0) {
        out << "{\"ok\":false,\"reason\":\"init_failed\",\"code\":" << rc
            << ",\"engine\":\"" << json_escape(g_engine_name.c_str()) << "\"}";
        return out.str();
    }
    if (api->shutdown != nullptr) {
        api->shutdown();
    }
    out << "{\"ok\":true,\"engine\":\"" << json_escape(g_engine_name.c_str()) << "\""
        << ",\"name\":\"" << json_escape(api->version != nullptr ? api->version() : "") << "\""
        << ",\"ms\":" << ms << "}";
    return out.str();
}

void nx_stop() {
    if (g_api != nullptr && g_api->stop != nullptr) {
        g_api->stop();
    }
}

std::string nx_host_version() {
    return "nxhost 0.7.0";
}

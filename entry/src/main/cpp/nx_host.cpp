// SPDX-License-Identifier: Apache-2.0
// Host: locates the compatibility engine (with optional per-engine routing),
// validates its ABI and forwards session control. With no engine present the
// shell still builds and runs, reporting NX_ERR_NO_ENGINE / NX_ERR_ENGINE_MATCH.
#include "nx_host.h"

#include <dlfcn.h>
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

static const char* kCandidates[] = {
    "libS2AEngine.so",
    "libnxengine.so",
    "libnxvkengine.so"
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

std::string nx_engine_info_json() {
    const NxEngineApi* api = resolve_engine(nullptr);
    std::ostringstream out;
    out << "{\"present\":" << (api != nullptr ? "true" : "false")
        << ",\"name\":\"" << (api != nullptr ? g_engine_name : std::string("none")) << "\""
        << ",\"version\":\"" << (api != nullptr && api->version != nullptr ? api->version() : "") << "\""
        << ",\"abi\":" << (api != nullptr ? api->abi_version : 0)
        << "}";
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

void nx_stop() {
    if (g_api != nullptr && g_api->stop != nullptr) {
        g_api->stop();
    }
}

std::string nx_host_version() {
    return "nxhost 0.5.1";
}

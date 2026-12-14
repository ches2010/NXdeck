// SPDX-License-Identifier: Apache-2.0
// Host: locates the compatibility engine, validates its ABI and forwards
// session control. With no engine present the shell still builds and runs,
// reporting NX_ERR_NO_ENGINE to the UI.
#include "nx_host.h"

#include <dlfcn.h>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

#include <hilog/log.h>
#include <native_window/external_window.h>

#include "nx_engine_api.h"

#define LOG_DOMAIN 0x0000
#define LOG_TAG "NXDeck"

static const NxEngineApi* g_api = nullptr;
static bool g_tried = false;
static std::string g_files_root;
static std::string g_cache_root;
static std::string g_engine_name;

static const char* kCandidates[] = {
    "libS2AEngine.so",
    "libnxengine.so"
};

static void tryLoadEngine() {
    if (g_tried) {
        return;
    }
    g_tried = true;
    for (const char* name : kCandidates) {
        void* handle = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        if (handle == nullptr) {
            OH_LOG_INFO(LOG_APP, "engine %{public}s not loadable: %{public}s", name, dlerror());
            continue;
        }
        NxGetEngineApiFn getApi = reinterpret_cast<NxGetEngineApiFn>(dlsym(handle, "nx_engine_get_api"));
        if (getApi == nullptr) {
            OH_LOG_WARN(LOG_APP, "engine %{public}s lacks nx_engine_get_api", name);
            dlclose(handle);
            continue;
        }
        const NxEngineApi* api = getApi();
        if (api == nullptr || api->abi_version != NX_ENGINE_ABI_VERSION) {
            OH_LOG_ERROR(LOG_APP, "engine %{public}s ABI mismatch", name);
            dlclose(handle);
            continue;
        }
        g_api = api;
        g_engine_name = name;
        OH_LOG_INFO(LOG_APP, "engine loaded: %{public}s", name);
        return;
    }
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
    tryLoadEngine();
    std::ostringstream out;
    out << "{\"present\":" << (g_api != nullptr ? "true" : "false")
        << ",\"name\":\"" << (g_api != nullptr ? g_engine_name : std::string("none")) << "\""
        << ",\"version\":\"" << (g_api != nullptr && g_api->version != nullptr ? g_api->version() : "") << "\""
        << ",\"abi\":" << (g_api != nullptr ? g_api->abi_version : 0)
        << "}";
    return out.str();
}

int nx_start(const char* title_id, const char* surface_id) {
    tryLoadEngine();
    if (title_id == nullptr || surface_id == nullptr) {
        return NX_ERR_BAD_ARGS;
    }
    if (g_api == nullptr) {
        return NX_ERR_NO_ENGINE;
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
    if (g_api->init != nullptr && g_api->init(&config) != 0) {
        OH_LOG_ERROR(LOG_APP, "engine init failed");
        return NX_ERR_ENGINE;
    }
    NxSessionConfig session;
    session.title_id = title_id;
    static std::string game_root;
    game_root = g_files_root + "/games/" + title_id;
    session.game_root = game_root.c_str();
    session.width = 0;
    session.height = 0;
    if (g_api->start(&session, window) != 0) {
        OH_LOG_ERROR(LOG_APP, "engine start failed");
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
    return "nxhost 0.1.0";
}

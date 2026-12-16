// SPDX-License-Identifier: Apache-2.0
// Host: locates the compatibility engine (with optional per-engine routing),
// validates its ABI and forwards session control. With no engine present the
// shell still builds and runs, reporting NX_ERR_NO_ENGINE / NX_ERR_ENGINE_MATCH.
#include "nx_host.h"

#include <dirent.h>
#include <dlfcn.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <unistd.h>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include <hilog/log.h>
#include <native_window/external_window.h>

#include "nx_engine_api.h"

static const NxEngineApi* g_api = nullptr;
static std::string g_engine_name;
static std::string g_files_root;
static std::string g_cache_root;
static void* g_engine_handle = nullptr;
static std::string g_engines_dir;   // <files>/engines: user-supplied engine .so

static const char* kCandidates[] = {
    "libnxdeckengine.so",   /* NXdeck engine: upstream dm HLE host + our adapter */
    "libS2AEngine.so",
    "libnxengine.so",
    "libnxvkengine.so",
    "libnxnaotengine.so"
};


// ---- engine inventory -------------------------------------------------------
// Built-in engines ship inside the HAP (loaded by bare name); external ones are
// dropped into <files>/engines/*.so so a real engine can be tried without
// rebuilding the app.

static std::vector<std::string> list_external_engines() {
    std::vector<std::string> out;
    if (g_engines_dir.empty()) {
        return out;
    }
    DIR* dir = opendir(g_engines_dir.c_str());
    if (dir == nullptr) {
        return out;
    }
    struct dirent* entry = nullptr;
    while ((entry = readdir(dir)) != nullptr) {
        std::string name(entry->d_name);
        if (name.size() <= 3 || name.compare(name.size() - 3, 3, ".so") != 0) {
            continue;
        }
        out.push_back(g_engines_dir + "/" + name);
    }
    closedir(dir);
    std::sort(out.begin(), out.end());
    return out;
}

static bool ids_contains(const char* ids, const char* want) {
    if (ids == nullptr || want == nullptr || want[0] == '\0') {
        return false;
    }
    const size_t want_len = strlen(want);
    const char* p = ids;
    while (*p != '\0') {
        const char* comma = strchr(p, ',');
        size_t len = comma != nullptr ? (size_t)(comma - p) : strlen(p);
        while (len > 0 && (*p == ' ' || *p == '\t')) { ++p; --len; }
        while (len > 0 && (p[len - 1] == ' ' || p[len - 1] == '\t')) { --len; }
        if (len == want_len && strncmp(p, want, want_len) == 0) {
            return true;
        }
        if (comma == nullptr) {
            break;
        }
        p = comma + 1;
    }
    return false;
}

struct EngineProbeInfo {
    std::string label;      // file name shown in the UI
    std::string path;       // absolute path (external) or bare name (builtin)
    std::string id;
    std::string version;
    uint32_t abi = 0;
    bool external = false;
    bool ok = false;
};

static void probe_engine_file(const char* path, bool external, std::vector<EngineProbeInfo>& out) {
    EngineProbeInfo info;
    info.path = path;
    info.external = external;
    const char* slash = strrchr(path, '/');
    info.label = slash != nullptr ? std::string(slash + 1) : std::string(path);
    void* handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        out.push_back(info);
        return;
    }
    NxGetEngineApiFn getApi = reinterpret_cast<NxGetEngineApiFn>(dlsym(handle, "nx_engine_get_api"));
    const NxEngineApi* api = getApi != nullptr ? getApi() : nullptr;
    if (api == nullptr || api->abi_version != NX_ENGINE_ABI_VERSION) {
        dlclose(handle);
        out.push_back(info);
        return;
    }
    const char* (*idsFn)(void) = reinterpret_cast<const char* (*)(void)>(dlsym(handle, "nx_engine_ids"));
    info.id = (idsFn != nullptr && idsFn() != nullptr) ? std::string(idsFn()) : std::string("(none)");
    info.version = api->version != nullptr ? std::string(api->version()) : std::string();
    info.abi = api->abi_version;
    info.ok = true;
    out.push_back(info);
    dlclose(handle);
}

static void collect_engines(std::vector<EngineProbeInfo>& out) {
    for (const char* name : kCandidates) {
        probe_engine_file(name, false, out);
    }
    for (const auto& path : list_external_engines()) {
        probe_engine_file(path.c_str(), true, out);
    }
}

static const NxEngineApi* resolve_engine(const char* engine_id) {
    const bool routed = engine_id != nullptr && engine_id[0] != '\0';
    std::vector<std::string> paths;
    for (const char* name : kCandidates) {
        paths.push_back(std::string(name));
    }
    for (const auto& path : list_external_engines()) {
        paths.push_back(path);
    }
    for (const auto& path : paths) {
        void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (handle == nullptr) {
            continue;
        }
        NxGetEngineApiFn getApi = reinterpret_cast<NxGetEngineApiFn>(dlsym(handle, "nx_engine_get_api"));
        const NxEngineApi* api = getApi != nullptr ? getApi() : nullptr;
        if (api == nullptr || api->abi_version != NX_ENGINE_ABI_VERSION) {
            dlclose(handle);
            continue;
        }
        if (routed) {
            const char* (*idsFn)(void) = reinterpret_cast<const char* (*)(void)>(dlsym(handle, "nx_engine_ids"));
            if (idsFn != nullptr && !ids_contains(idsFn(), engine_id)) {
                dlclose(handle);
                continue;
            }
        }
        g_api = api;
        g_engine_handle = handle;
        g_engine_name = path;
        OH_LOG_INFO(LOG_APP, "nxhost: engine %{public}s selected", path.c_str());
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
    if (files_root != nullptr) {
        g_engines_dir = g_files_root + "/engines";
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
    std::vector<EngineProbeInfo> engines;
    collect_engines(engines);

    std::ostringstream out;
    std::ostringstream list;
    bool present = false;
    std::string firstName = "none";
    std::string firstVersion;
    uint32_t firstAbi = 0;
    bool firstEntry = true;
    for (const auto& e : engines) {
        if (!e.ok) {
            continue;
        }
        if (!firstEntry) {
            list << ",";
        }
        firstEntry = false;
        list << "{\"name\":\"" << json_escape(e.label.c_str()) << "\""
             << ",\"id\":\"" << json_escape(e.id.c_str()) << "\""
             << ",\"version\":\"" << json_escape(e.version.c_str()) << "\""
             << ",\"abi\":" << e.abi
             << ",\"source\":\"" << (e.external ? "external" : "builtin") << "\""
             << ",\"path\":\"" << json_escape(e.path.c_str()) << "\"}";
        if (!present) {
            present = true;
            firstName = e.label;
            firstVersion = e.version;
            firstAbi = e.abi;
        }
    }
    out << "{\"present\":" << (present ? "true" : "false")
        << ",\"name\":\"" << json_escape(firstName.c_str()) << "\""
        << ",\"version\":\"" << json_escape(firstVersion.c_str()) << "\""
        << ",\"abi\":" << firstAbi
        << ",\"engines\":[" << list.str() << "]}";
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
    return "nxhost 0.8.0";
}

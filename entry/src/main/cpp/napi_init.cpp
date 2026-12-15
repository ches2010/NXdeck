// SPDX-License-Identifier: Apache-2.0
#include "napi/native_api.h"
#include "nx_host.h"

static napi_value Configure(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2] = {nullptr, nullptr};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return nullptr;
    }
    char files[1024] = {0};
    char cache[1024] = {0};
    size_t len = 0;
    napi_get_value_string_utf8(env, argv[0], files, sizeof(files), &len);
    napi_get_value_string_utf8(env, argv[1], cache, sizeof(cache), &len);
    nx_configure(files, cache);
    return nullptr;
}

static napi_value EngineInfo(napi_env env, napi_callback_info info) {
    std::string json = nx_engine_info_json();
    napi_value out = nullptr;
    napi_create_string_utf8(env, json.c_str(), json.size(), &out);
    return out;
}

static napi_value Start(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3] = {nullptr, nullptr, nullptr};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    char title[128] = {0};
    char surface[64] = {0};
    char engine[64] = {0};
    size_t len = 0;
    if (argc >= 1) {
        napi_get_value_string_utf8(env, argv[0], title, sizeof(title), &len);
    }
    if (argc >= 2) {
        napi_get_value_string_utf8(env, argv[1], surface, sizeof(surface), &len);
    }
    if (argc >= 3) {
        napi_get_value_string_utf8(env, argv[2], engine, sizeof(engine), &len);
    }
    int code = nx_start(title, surface, engine);
    napi_value out = nullptr;
    napi_create_int32(env, code, &out);
    return out;
}

static napi_value Stop(napi_env env, napi_callback_info info) {
    nx_stop();
    return nullptr;
}

static napi_value EngineStats(napi_env env, napi_callback_info info) {
    std::string json = nx_engine_stats_json();
    napi_value out = nullptr;
    napi_create_string_utf8(env, json.c_str(), json.size(), &out);
    return out;
}

static napi_value Probe(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1] = {nullptr};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    char engine[64] = {0};
    size_t len = 0;
    if (argc >= 1) {
        napi_get_value_string_utf8(env, argv[0], engine, sizeof(engine), &len);
    }
    std::string json = nx_probe_engine_json(engine);
    napi_value out = nullptr;
    napi_create_string_utf8(env, json.c_str(), json.size(), &out);
    return out;
}

static napi_value Version(napi_env env, napi_callback_info info) {
    std::string v = nx_host_version();
    napi_value out = nullptr;
    napi_create_string_utf8(env, v.c_str(), v.size(), &out);
    return out;
}

static napi_value Init(napi_env env, napi_value exports) {
    napi_property_descriptor desc[] = {
        {"configure", nullptr, Configure, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"engineInfo", nullptr, EngineInfo, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"start", nullptr, Start, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"stop", nullptr, Stop, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"engineStats", nullptr, EngineStats, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"probe", nullptr, Probe, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"version", nullptr, Version, nullptr, nullptr, nullptr, napi_default, nullptr}
    };
    napi_define_properties(env, exports, sizeof(desc) / sizeof(desc[0]), desc);
    return exports;
}

static napi_module g_module = {1, 0, nullptr, Init, "nxhost", nullptr, {0}};

extern "C" __attribute__((constructor)) void NxHostRegister(void) {
    napi_module_register(&g_module);
}

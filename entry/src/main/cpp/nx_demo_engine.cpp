// SPDX-License-Identifier: Apache-2.0
// Reference demo engine: exercises the nx_engine_api contract end-to-end
// (init / start / stop / shutdown) WITHOUT shipping game code or graphics.
// Swap in a real compatibility engine (libS2AEngine.so) for actual games;
// the host prefers libS2AEngine.so and falls back to libnxengine.so.
#include "nx_engine_api.h"

#include <hilog/log.h>

static bool g_inited = false;

static int demo_init(const NxEngineConfig* config) {
    (void)config;
    g_inited = true;
    OH_LOG_INFO(LOG_APP, "nxdemo: engine init");
    return NX_OK;
}

static int demo_start(const NxSessionConfig* session, void* window) {
    (void)window;
    if (!g_inited) {
        return NX_ERR_ENGINE;
    }
    if (session == nullptr || session->title_id == nullptr) {
        return NX_ERR_BAD_ARGS;
    }
    OH_LOG_INFO(LOG_APP, "nxdemo: start title=%{public}s (demo, no graphics)", session->title_id);
    return NX_OK;
}

static int demo_stop(void) {
    OH_LOG_INFO(LOG_APP, "nxdemo: stop");
    return NX_OK;
}

static void demo_shutdown(void) {
    g_inited = false;
    OH_LOG_INFO(LOG_APP, "nxdemo: shutdown");
}

static const char* demo_version(void) {
    return "nxdemo 0.2.0";
}

static const NxEngineApi g_nxdemo_api = {
    NX_ENGINE_ABI_VERSION,
    demo_init,
    demo_start,
    demo_stop,
    demo_shutdown,
    demo_version
};

extern "C" const NxEngineApi* nx_engine_get_api(void) {
    return &g_nxdemo_api;
}

extern "C" const char* nx_engine_ids(void) {
    return "nxdemo";
}

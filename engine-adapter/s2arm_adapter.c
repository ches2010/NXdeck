// SPDX-License-Identifier: Apache-2.0
// Template adapter for the S2Arm ohos engine.
// Fill the TODO hooks once the upstream entry points are public; until then this
// compiles to a no-op engine so the integration path can be exercised.
#include "nx_engine_api.h"

static int s2arm_init(const NxEngineConfig* config) {
    // TODO: call upstream S2Arm ohos init with config->files_root / cache_root.
    (void)config;
    return 0;
}

static int s2arm_start(const NxSessionConfig* session, void* native_window) {
    // TODO: map to upstream session start (title_id, game_root, OHNativeWindow).
    (void)session;
    (void)native_window;
    return 0;
}

static int s2arm_stop(void) {
    // TODO: upstream stop.
    return 0;
}

static void s2arm_shutdown(void) {
    // TODO: upstream shutdown.
}

static const char* s2arm_version(void) {
    return "s2arm-adapter-template 0.1.0";
}

static const NxEngineApi g_s2arm_api = {
    NX_ENGINE_ABI_VERSION,
    s2arm_init,
    s2arm_start,
    s2arm_stop,
    s2arm_shutdown,
    s2arm_version
};

#ifdef __cplusplus
extern "C" {
#endif

const NxEngineApi* nx_engine_get_api(void) {
    return &g_s2arm_api;
}

const char* nx_engine_ids(void) {
    return "s2arm";
}

#ifdef __cplusplus
}
#endif

// SPDX-License-Identifier: Apache-2.0
// Template adapter for a NX2Harmony-derived engine library.
// NX2Harmony ships per-game HAPs; repack its engine library against this contract.
#include "nx_engine_api.h"

static int nx2h_init(const NxEngineConfig* config) {
    // TODO: map to NX2Harmony engine init.
    (void)config;
    return 0;
}

static int nx2h_start(const NxSessionConfig* session, void* native_window) {
    // TODO: map to NX2Harmony session start.
    (void)session;
    (void)native_window;
    return 0;
}

static int nx2h_stop(void) {
    return 0;
}

static void nx2h_shutdown(void) {
}

static const char* nx2h_version(void) {
    return "nx2harmony-adapter-template 0.1.0";
}

static const NxEngineApi g_nx2h_api = {
    NX_ENGINE_ABI_VERSION,
    nx2h_init,
    nx2h_start,
    nx2h_stop,
    nx2h_shutdown,
    nx2h_version
};

#ifdef __cplusplus
extern "C" {
#endif

const NxEngineApi* nx_engine_get_api(void) {
    return &g_nx2h_api;
}

const char* nx_engine_ids(void) {
    return "nx2harmony";
}

#ifdef __cplusplus
}
#endif

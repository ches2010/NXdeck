// SPDX-License-Identifier: Apache-2.0
// NXdeck engine adapter.
//
// Compiled into the upstream dm library (it is dropped into dm/ohos/ before the build, so it sees
// front_ohos.c's entry points directly) and exports the NXdeck engine ABI v1. The shell never sees
// dm: it only knows NxEngineApi.
//
// Upstream entry points used (dm/ohos/front_ohos.c):
//   dm_ohos_game_start(root, save, temp)  sets DM_* from root and runs the guest on the calling thread
//   dm_ohos_front_set_surface(id, w, h)   binds the ArkTS XComponent surface (VkSurfaceOHOS)
//   dm_ohos_front_surface_lost()          drops the swapchain built on that surface
//   dm_ohos_prepare_exit(why)             flushes host state and drains graphics before teardown

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/stat.h>
#include <native_window/external_window.h>

#include "nx_engine_api.h"

#define NX_DECK_EXPORT __attribute__((visibility("default")))

// ---- upstream dm (same .so, hidden visibility is fine) -------------------------------------------
extern void dm_ohos_game_start(const char *root, const char *save, const char *temp);
extern void dm_ohos_front_set_surface(uint64_t surface_id, int w, int h);
extern void dm_ohos_front_surface_lost(void);
extern void dm_ohos_prepare_exit(const char *why);

static pthread_t g_thread;
static int       g_running;          /* 1 between a successful start and stop */
static char      g_root[1024];
static char      g_save[1024];
static char      g_temp[1024];
static char      g_files[1024];
static char      g_cache[1024];
static char      g_title[64];

static void copy_str(char *dst, size_t cap, const char *src) {
    if (!src) { dst[0] = 0; return; }
    snprintf(dst, cap, "%s", src);
}

static void *guest_main(void *arg) {
    (void)arg;
    /* Runs the rewritten modules under the dm HLE host until the game returns. */
    dm_ohos_game_start(g_root, g_save, g_temp);
    __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
    return NULL;
}

static int deck_init(const NxEngineConfig *cfg) {
    if (!cfg) return NX_ERR_BAD_ARGS;
    if (cfg->abi_version != NX_ENGINE_ABI_VERSION) return NX_ERR_BAD_ARGS;
    copy_str(g_files, sizeof g_files, cfg->files_root);
    copy_str(g_cache, sizeof g_cache, cfg->cache_root);
    return NX_OK;
}

static int deck_start(const NxSessionConfig *s, void *native_window) {
    if (!s || !s->game_root || !*s->game_root) return NX_ERR_BAD_ARGS;
    if (__atomic_load_n(&g_running, __ATOMIC_ACQUIRE)) return NX_ERR_ENGINE;   /* one session at a time */

    copy_str(g_root, sizeof g_root, s->game_root);
    copy_str(g_title, sizeof g_title, s->title_id ? s->title_id : "unknown");

    /* Save and temp live under the game root, so the platform snapshot of games/<id>/saves covers them. */
    snprintf(g_save, sizeof g_save, "%s/saves", g_root);
    mkdir(g_save, 0700);
    if (g_cache[0]) snprintf(g_temp, sizeof g_temp, "%s/dm", g_cache);
    else            snprintf(g_temp, sizeof g_temp, "%s/temp", g_root);
    mkdir(g_temp, 0700);

    /* The shader library the pack may carry (offline SPIR-V). */
    {
        char p[1200];
        struct stat st;
        snprintf(p, sizeof p, "%s/shaders.dmsv", g_root);
        if (!stat(p, &st) && S_ISREG(st.st_mode)) setenv("DM_VK_SHADERS", p, 1);
    }

    if (native_window) {
        uint64_t id = 0;
        if (OH_NativeWindow_GetSurfaceId((OHNativeWindow *)native_window, &id) == 0 && id) {
            dm_ohos_front_set_surface(id, (int)s->width, (int)s->height);
        }
    }

    __atomic_store_n(&g_running, 1, __ATOMIC_RELEASE);
    if (pthread_create(&g_thread, NULL, guest_main, NULL) != 0) {
        __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
        return NX_ERR_ENGINE;
    }
    pthread_detach(g_thread);
    return NX_OK;
}

static int deck_stop(void) {
    if (!__atomic_load_n(&g_running, __ATOMIC_ACQUIRE)) return NX_OK;
    /* Best effort: dm tears its host state down; the guest thread unwinds on its own. */
    dm_ohos_prepare_exit("nxdeck stop");
    dm_ohos_front_surface_lost();
    __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
    return NX_OK;
}

static void deck_shutdown(void) {
    if (__atomic_load_n(&g_running, __ATOMIC_ACQUIRE)) (void)deck_stop();
    g_files[0] = g_cache[0] = 0;
}

static const char *deck_version(void) { return "deck(dm) 0.1.0"; }

NX_DECK_EXPORT const char *nx_engine_ids(void) { return "deck"; }

NX_DECK_EXPORT const char *nx_engine_stats(void) {
    static char json[256];
    snprintf(json, sizeof json,
             "{\"engine\":\"deck\",\"title\":\"%s\",\"jit\":0,\"running\":%d}",
             g_title[0] ? g_title : "-", __atomic_load_n(&g_running, __ATOMIC_ACQUIRE));
    return json;
}

NX_DECK_EXPORT const NxEngineApi *nx_engine_get_api(void) {
    static const NxEngineApi api = {
        NX_ENGINE_ABI_VERSION,
        deck_init,
        deck_start,
        deck_stop,
        deck_shutdown,
        deck_version,
    };
    return &api;
}

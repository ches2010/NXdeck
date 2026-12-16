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

#include <dirent.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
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
static char      g_base[1024];         /* <root>/payload when the pack keeps its files there */
static FILE     *g_log;

/* deck.log beside the other engine logs: <files>/logs/deck.log */
static void dlog(const char *fmt, ...) {
    if (g_log == NULL) return;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm;
    localtime_r(&ts.tv_sec, &tm);
    fprintf(g_log, "%04d-%02d-%02d %02d:%02d:%02d.%03ld ", tm.tm_year + 1900, tm.tm_mon + 1,
            tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, ts.tv_nsec / 1000000);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

static void open_log(void) {
    if (g_log != NULL || g_files[0] == 0) return;
    char dir[1100], path[1200];
    snprintf(dir, sizeof dir, "%s/logs", g_files);
    mkdir(dir, 0700);
    snprintf(path, sizeof path, "%s/deck.log", dir);
    g_log = fopen(path, "a");
}

static void copy_str(char *dst, size_t cap, const char *src) {
    if (!src) { dst[0] = 0; return; }
    snprintf(dst, cap, "%s", src);
}

static void *guest_main(void *arg) {
    (void)arg;
    /* Runs the rewritten modules under the dm HLE host until the game returns. */
    dlog("guest: entering dm_ohos_game_start root=%s save=%s temp=%s", g_base, g_save, g_temp);
    dm_ohos_game_start(g_base, g_save, g_temp);
    dlog("guest: dm_ohos_game_start returned");
    __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
    return NULL;
}

static int deck_init(const NxEngineConfig *cfg) {
    if (!cfg) return NX_ERR_BAD_ARGS;
    if (cfg->abi_version != NX_ENGINE_ABI_VERSION) return NX_ERR_BAD_ARGS;
    copy_str(g_files, sizeof g_files, cfg->files_root);
    copy_str(g_cache, sizeof g_cache, cfg->cache_root);
    open_log();
    dlog("init: files=%s cache=%s abi=%u", g_files, g_cache, (unsigned)cfg->abi_version);
    return NX_OK;
}

/* A rewritten module must be an ELF64 aarch64 image; handing upstream anything else
 * would fail inside load_modules, where a die() takes the whole app with it. */
static int is_elf64_aarch64(const char *path) {
    unsigned char h[64];
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size < 4096) return 0;   /* a rewritten module is at least tens of KB */
    FILE *f = fopen(path, "rb");
    if (f == NULL) return 0;
    size_t n = fread(h, 1, sizeof h, f);
    fclose(f);
    if (n < 64) return 0;
    if (!(h[0] == 0x7f && h[1] == 'E' && h[2] == 'L' && h[3] == 'F')) return 0;
    if (h[4] != 2) return 0;                       /* ELFCLASS64 */
    if (h[5] != 1) return 0;                       /* little endian */
    if (h[18] != 0xb7 || h[19] != 0x00) return 0;  /* EM_AARCH64 */
    if (h[16] != 3 || h[17] != 0x00) return 0;     /* ET_DYN (the rewriter emits a shared object) */
    if (h[56] == 0 && h[57] == 0) return 0;        /* e_phnum must not be zero */
    return 1;
}

/* Upstream's runtime host calls die() (which ends the process) when the pack has no
 * profile.tsv or no rewritten module. Check first so the shell gets -4, not a crash. */
static int pack_ready(const char *root) {
    char p[1200];
    struct stat st;
    snprintf(p, sizeof p, "%s/profile.tsv", root);
    if (stat(p, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0) {
        dlog("[RED] no profile.tsv under %s (a runtime build needs the pack's table)", root);
        return 0;
    }
    int n = 0, bad = 0;
    snprintf(p, sizeof p, "%s/mods", root);
    DIR *d = opendir(p);
    if (d != NULL) {
        struct dirent *e;
        char full[1400];
        while ((e = readdir(d)) != NULL) {
            size_t l = strlen(e->d_name);
            if (l <= 12 || strcmp(e->d_name + l - 12, ".patched.bin") != 0) continue;
            snprintf(full, sizeof full, "%s/%s", p, e->d_name);
            if (is_elf64_aarch64(full)) n++;
            else { bad++; dlog("[RED] not an ELF64 aarch64 module: %s", full); }
        }
        closedir(d);
    }
    if (n == 0) {
        dlog("[RED] no usable *.patched.bin under %s/mods (%d rejected)", p, bad);
        return 0;
    }
    dlog("pack: profile.tsv ok, %d module(s)", n);
    return 1;
}

static int deck_start(const NxSessionConfig *s, void *native_window) {
    if (!s || !s->game_root || !*s->game_root) return NX_ERR_BAD_ARGS;
    if (__atomic_load_n(&g_running, __ATOMIC_ACQUIRE)) return NX_ERR_ENGINE;   /* one session at a time */
    open_log();

    copy_str(g_root, sizeof g_root, s->game_root);
    /* .nxpack keeps its files under payload/; upstream dm expects them at the pack root. */
    {
        struct stat st;
        snprintf(g_base, sizeof g_base, "%s/payload", g_root);
        if (stat(g_base, &st) != 0 || !S_ISDIR(st.st_mode)) copy_str(g_base, sizeof g_base, g_root);
    }
    if (!pack_ready(g_base)) return NX_ERR_ENGINE;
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

    int surface_w = (int)s->width, surface_h = (int)s->height;
    if (native_window) {
        uint64_t id = 0;
        if (OH_NativeWindow_GetSurfaceId((OHNativeWindow *)native_window, &id) == 0 && id) {
            dm_ohos_front_set_surface(id, surface_w, surface_h);
            dlog("start: surface id=%llu %dx%d", (unsigned long long)id, surface_w, surface_h);
        } else {
            dlog("start: no surface id from the native window");
        }
    } else {
        dlog("start: no native window (headless)");
    }

    dlog("start: title=%s root=%s", g_title, g_root);
    __atomic_store_n(&g_running, 1, __ATOMIC_RELEASE);
    if (pthread_create(&g_thread, NULL, guest_main, NULL) != 0) {
        __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
        dlog("start: pthread_create failed");
        return NX_ERR_ENGINE;
    }
    pthread_detach(g_thread);
    dlog("start: guest thread launched");
    return NX_OK;
}

static int deck_stop(void) {
    if (!__atomic_load_n(&g_running, __ATOMIC_ACQUIRE)) {
        dlog("stop: idle");
        return NX_OK;
    }
    dlog("stop: begin");
    /* Best effort: dm tears its host state down; the guest thread unwinds on its own. */
    dm_ohos_prepare_exit("nxdeck stop");
    dm_ohos_front_surface_lost();
    __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
    dlog("stop: done");
    return NX_OK;
}

static void deck_shutdown(void) {
    if (__atomic_load_n(&g_running, __ATOMIC_ACQUIRE)) (void)deck_stop();
    dlog("shutdown");
    g_files[0] = g_cache[0] = 0;
}

static const char *deck_version(void) { return "deck(dm) 0.1.1"; }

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

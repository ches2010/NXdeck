// SPDX-License-Identifier: Apache-2.0
// NXDeck engine contract: the shell never generates code at runtime and never
// ships game content; a compatibility engine is loaded as a separate .so.
#ifndef NX_ENGINE_API_H
#define NX_ENGINE_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NX_ENGINE_ABI_VERSION 1u

typedef struct NxEngineConfig {
    const char* files_root;   /* application files directory (game roots live under games/) */
    const char* cache_root;   /* application cache directory */
    uint32_t    abi_version;  /* must be NX_ENGINE_ABI_VERSION */
} NxEngineConfig;

typedef struct NxSessionConfig {
    const char* title_id;     /* 16-hex program id, matches the installed game root name */
    const char* game_root;    /* <files_root>/games/<title_id> */
    uint32_t    width;        /* physical pixels, 0 = engine decides */
    uint32_t    height;
} NxSessionConfig;

typedef struct NxEngineApi {
    uint32_t abi_version;
    /* one-time init; returns 0 on success */
    int  (*init)(const NxEngineConfig* config);
    /* start a session on the given OHNativeWindow; returns 0 on success */
    int  (*start)(const NxSessionConfig* session, void* native_window);
    /* stop the current session; safe to call when idle */
    int  (*stop)(void);
    /* release engine resources */
    void (*shutdown)(void);
    /* human-readable engine version, may be NULL */
    const char* (*version)(void);
} NxEngineApi;

/* The engine .so must export:
 *   const NxEngineApi* nx_engine_get_api(void);
 * Optionally export (for engine routing):
 *   const char* nx_engine_ids(void);   // comma-separated engine ids it serves
 */
typedef const NxEngineApi* (*NxGetEngineApiFn)(void);

/* Session result codes (shared with the ArkTS side) */
#define NX_OK             0
#define NX_ERR_BAD_ARGS   (-1)
#define NX_ERR_NO_ENGINE  (-2)
#define NX_ERR_SURFACE    (-3)
#define NX_ERR_ENGINE     (-4)
#define NX_ERR_ENGINE_MATCH (-5)

#ifdef __cplusplus
}
#endif

#endif /* NX_ENGINE_API_H */

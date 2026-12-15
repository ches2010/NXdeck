// SPDX-License-Identifier: Apache-2.0
#ifndef NX_HOST_H
#define NX_HOST_H

#include <string>

void nx_configure(const char* files_root, const char* cache_root);
std::string nx_engine_info_json();
/* Session statistics (fps / percentiles / RSS); JSON, never null. */
std::string nx_engine_stats_json();
/* One-shot engine self test: init + shutdown, no session, no surface. */
std::string nx_probe_engine_json(const char* engine_id);
int nx_start(const char* title_id, const char* surface_id, const char* engine_id);
void nx_stop();
std::string nx_host_version();

#endif /* NX_HOST_H */

/*
 * Local shim for LittleFS configuration.
 * Purpose: avoid redefining macros/functions from platform LittleFS.
 * When TAL_KV_USE_PLATFORM_LITTLEFS=1, tal_kv should rely on platform
 * lfs.h / lfs_util.h instead of its own vendored config.
 */
#ifndef DEMO1_LFS_CONFIG_SHIM_H
#define DEMO1_LFS_CONFIG_SHIM_H

/* Intentionally empty. */

#endif /* DEMO1_LFS_CONFIG_SHIM_H */

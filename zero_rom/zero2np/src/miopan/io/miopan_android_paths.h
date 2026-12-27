#ifndef MIOPAN_ANDROID_PATHS_H
#define MIOPAN_ANDROID_PATHS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Cross-platform external storage layout for MioPan-Remake.
 *
 * On Android ARM64 this resolves to the app-specific external files folder
 * (/sdcard/Android/data/io.github.mikompilation.miopan/files/) via
 * SDL_GetAndroidExternalStoragePath(), requiring no runtime storage prompts
 * on Android 10-15.  On desktop it falls back to MIOPAN_USER_DIR or
 * SDL_GetPrefPath("Mikompilation", "MioPan").
 *
 * Expected directory layout under the root:
 *   iso/                      user disc images (.iso) or extracted data
 *   memcard/                  PS2 memory-card saves
 *   textures/dump/<session>/  smart live-dumped PNG textures
 *   textures/custom/          unlimited 32-bit RGBA PNG texture overrides
 *   models/                   mio_head.glb / mayu_head.glb mesh overrides
 */

/* Returns 1 when running on Android, 0 on desktop hosts. */
int MioPan_StorageIsAndroid(void);

/* Creates the root and all standard subdirectories if missing.
 * Safe to call repeatedly; returns 1 when all directories exist. */
int MioPan_StorageEnsureLayout(void);

/* Cached root and standard subdirectory paths, each with a trailing '/'. */
const char *MioPan_StorageRootDir(void);
const char *MioPan_StorageIsoDir(void);
const char *MioPan_StorageSavesDir(void);
const char *MioPan_StorageTexturesRootDir(void);
const char *MioPan_StorageTexturesCustomDir(void);
const char *MioPan_StorageModelsDir(void);

/* Resolves and creates textures/dump/<session>/ (sanitized subfolder name).
 * Empty or null `session` defaults to "act1". */
int MioPan_StoragePrepareDumpSessionDir(const char *session,
                                        char *out,
                                        size_t out_size);

/* Joins `dir_with_slash` and `filename` into `out`, checking buffer bounds. */
int MioPan_StorageJoin(const char *dir_with_slash,
                       const char *filename,
                       char *out,
                       size_t out_size);

#ifdef __cplusplus
}
#endif

#endif /* MIOPAN_ANDROID_PATHS_H */

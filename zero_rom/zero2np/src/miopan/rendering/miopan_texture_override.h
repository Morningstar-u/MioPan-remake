#ifndef MIOPAN_TEXTURE_OVERRIDE_H
#define MIOPAN_TEXTURE_OVERRIDE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Smart Live Texture Dumper & Unlimited 32-bit RGBA PNG Override Loader.
 *
 * - Computes deterministic 64-bit FNV-1a hashes from decoded PS2 pixel+CLUT
 *   data and caches every seen hash in an in-memory std::unordered_set
 *   (0.0 ms disk I/O overhead per frame).
 * - Strict non-overwrite dump rule: saves textures/dump/<session>/<hash>.png
 *   ONLY when neither that dump file nor a custom override exists on disk.
 * - Custom override rule: before GPU upload, checks textures/custom/ (and all
 *   subfolders indexed once at startup/reload) and replaces PS2 256-color
 *   textures with full 32-bit RGBA PNGs (arbitrary resolution).
 */

void MioPan_TexOverrideInit(void);
void MioPan_TexOverrideShutdown(void);

/* Rescans textures/custom/ recursively to pick up newly added PNG packs. */
void MioPan_TexOverrideReloadCustomIndex(void);

/* Live dump toggle (default: 0 / false) and session subfolder ("act1"). */
void MioPan_TexOverrideSetDumpEnabled(int enabled);
int  MioPan_TexOverrideGetDumpEnabled(void);
void MioPan_TexOverrideSetDumpSession(const char *session);
const char *MioPan_TexOverrideGetDumpSession(void);

/* Statistics for the Dear ImGui panel. */
uint64_t MioPan_TexOverrideGetDumpedCount(void);
uint64_t MioPan_TexOverrideGetOverriddenCount(void);
size_t   MioPan_TexOverrideGetCustomIndexCount(void);

/* Deterministic 64-bit FNV-1a hash helpers. */
uint64_t MioPan_TexOverrideHashRgba(const unsigned char *rgba,
                                    int width,
                                    int height);
uint64_t MioPan_TexOverrideHashPixelClut(const unsigned char *pixels,
                                         size_t pixel_bytes,
                                         const unsigned char *clut,
                                         size_t clut_bytes,
                                         int width,
                                         int height);
/*
 * Called directly before uploading a decoded PS2 texture to SDL_GPU:
 *   1. Uses `explicit_hash` if non-zero, otherwise hashes `rgba`.
 *   2. Checks custom PNG override map; if found, decodes 32-bit RGBA into
 *      `*out_override_rgba` (free with MioPan_TexOverrideFreeBuffer) and
 *      sets `*out_w`, `*out_h`, returning 1.
 *   3. Otherwise, if live dump is enabled and hash is unseen, writes
 *      textures/dump/<session>/<hash_hex>.png (strict non-overwrite) and
 *      returns 0.
 */
int MioPan_TexOverrideProcessRgba(uint64_t explicit_hash,
                                  const unsigned char *rgba,
                                  int width,
                                  int height,
                                  unsigned char **out_override_rgba,
                                  int *out_w,
                                  int *out_h);

void MioPan_TexOverrideFreeBuffer(unsigned char *buffer);

#ifdef __cplusplus
}

namespace MioPanTexOverride
{
/* Renders "Live Dump Textures" checkbox, "Dump Session Subfolder" input,
 * reload button, and live counters inside the active Dear ImGui window. */
void DrawImGuiControls();
} // namespace MioPanTexOverride
#endif

#endif /* MIOPAN_TEXTURE_OVERRIDE_H */

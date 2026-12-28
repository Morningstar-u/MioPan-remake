#ifndef MIOPAN_GLB_HEAD_INJECT_H
#define MIOPAN_GLB_HEAD_INJECT_H

#include <SDL3/SDL_gpu.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Modern 3D Head & Hair Mesh Injection (.glb via cgltf).
 *
 * Loads optional high-detail replacement heads from external storage:
 *   models/mio_head.glb
 *   models/mayu_head.glb
 *
 * When a model is loaded and enabled, the original PS2 head/hair submeshes
 * on the neck/head bone may be suppressed via MioPan_GlbHeadShouldSuppressPs2()
 * and the replacement meshes (including alpha-blended hair strands) are drawn
 * transformed by CharacterNeckWorldMatrix * OffsetScaleMatrix.
 */

enum
{
    MIOPAN_GLB_CHAR_MIO = 0,
    MIOPAN_GLB_CHAR_MAYU = 1,
    MIOPAN_GLB_CHAR_COUNT = 2
};

typedef struct MioPan_GlbHeadTransform
{
    int   enabled;
    int   suppress_ps2_head;
    float scale;
    float offset[3];      /* X, Y, Z local offset from neck bone */
    float rot_deg[3];     /* Pitch (X), Yaw (Y), Roll (Z) in degrees */
} MioPan_GlbHeadTransform;

typedef struct MioPan_GlbHeadLighting
{
    float moon_dir[3];
    float moon_intensity;
    float moon_color[3];
    float ambient_sky[3];
    float ambient_ground[3];
    float ambient_intensity;
    float flash_pos[3];
    float flash_intensity;
    float flash_dir[3];
    float flash_color[3];
    float fog_color[3];
    float fog_density;
} MioPan_GlbHeadLighting;
int  MioPan_GlbHeadInit(SDL_GPUDevice *device,
                        SDL_GPUTextureFormat color_format,
                        SDL_GPUTextureFormat depth_format);
void MioPan_GlbHeadShutdown(void);
void MioPan_GlbHeadReload(void);

int  MioPan_GlbHeadIsLoaded(int character_id);
int  MioPan_GlbHeadShouldSuppressPs2(int character_id);

void MioPan_GlbHeadSetTransform(int character_id,
                                const MioPan_GlbHeadTransform *in_transform);
void MioPan_GlbHeadGetTransform(int character_id,
                                MioPan_GlbHeadTransform *out_transform);

/* Records GPU upload transfers for newly loaded meshes/textures;
 * call OUTSIDE an active SDL_GPURenderPass. */
void MioPan_GlbHeadPrepareFrame(SDL_GPUCommandBuffer *cmd);

/* Draws the active character's .glb head & hair inside an active render pass.
 * `neck_world_4x4` and `view_proj_4x4` are 16-float row/column-compatible
 * matrices (PS2 row-major matLocalWorld is converted automatically). */
void MioPan_GlbHeadRender(SDL_GPUCommandBuffer *cmd,
                          SDL_GPURenderPass *pass,
                          int character_id,
                          const float neck_world_4x4[16],
                          const float view_proj_4x4[16],
                          const MioPan_GlbHeadLighting *lighting);

#ifdef __cplusplus
}

namespace MioPanGlbHead
{
/* Renders per-character enable/suppress checkboxes and Scale / Offset XYZ /
 * Pitch-Yaw-Roll calibration sliders in the active Dear ImGui window. */
void DrawImGuiControls();
} // namespace MioPanGlbHead
#endif

#endif /* MIOPAN_GLB_HEAD_INJECT_H */

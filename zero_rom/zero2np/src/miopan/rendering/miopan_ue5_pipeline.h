#ifndef MIOPAN_UE5_PIPELINE_H
#define MIOPAN_UE5_PIPELINE_H

#include <SDL3/SDL_gpu.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Katana Engine + UE5 Nocturnal Rendering Pipeline Orchestrator (SDL3 GPU).
 *
 * Executes:
 *   1. Procedural 3D Rayleigh + Mie Sky Dome (moon disc, corona, FBM clouds)
 *   2. Half-res (0.5x) Planar Reflection FBO helper + Puddle SSR composite
 *   3. 4-sample UE5 GTAO-Lite contact occlusion
 *   4. Screen-space Volumetric Moon God Rays
 *   5. UE5 Dual-Kawase Bloom pyramid (3 downsample + 3 upsample mips)
 *   6. Final Katana Engine post-process (height+depth fog, barrel distortion,
 *      ghost chromatic aberration, Bleach-Bypass LUT, ACES, temporal grain)
 */

typedef struct MioPan_Ue5Settings
{
    int   enable_sky_dome;
    int   enable_puddle_ssr;
    int   enable_gtao_lite;
    int   enable_god_rays;
    int   enable_bloom;
    int   enable_katana_grade;
    float time_sec;
    float water_height_y;
    float wetness_strength;
    float planar_weight;
    float ssr_steps;
    float fog_density;
    float fog_height_falloff;
    float fog_max_opacity;
    float fog_color[3];
    float moon_dir[3];
    float moon_color[3];
    float moon_intensity;
    float cloud_coverage;
    float star_intensity;
    float ao_intensity;
    float bloom_intensity;
    float bloom_threshold;
    float god_ray_intensity;
    float exposure;
    float bleach_bypass;
    float saturation;
    float contrast;
    float film_grain;
    float barrel_distortion;
    float chroma_aberration;
    float vignette;
    float ghost_proximity;
    int   y_down_world;
    int   reversed_z;
} MioPan_Ue5Settings;
typedef struct MioPan_Ue5FrameContext
{
    Uint32 width;
    Uint32 height;
    float  camera_pos[3];
    float  view_proj[16];
    float  inv_view_proj[16];
    float  near_plane_m;
    float  far_plane_m;
    float  moon_screen_uv[2];
    float  moon_visible;
    SDL_GPUTexture *scene_color;
    SDL_GPUTexture *scene_depth;
    SDL_GPUTexture *final_output;
} MioPan_Ue5FrameContext;

int  MioPan_Ue5Init(SDL_GPUDevice *device,
                    SDL_GPUTextureFormat color_format,
                    SDL_GPUTextureFormat depth_format);
void MioPan_Ue5Shutdown(void);

void MioPan_Ue5SetSettings(const MioPan_Ue5Settings *settings);
void MioPan_Ue5GetSettings(MioPan_Ue5Settings *out_settings);

/* Returns the half-resolution planar reflection color target (0.5x).
 * Automatically allocates or resizes to match the scene resolution. */
SDL_GPUTexture *MioPan_Ue5GetPlanarTarget(Uint32 scene_w, Uint32 scene_h);

/* Builds a mirrored View-Projection matrix across horizontal plane `y_water`
 * with Lengyel oblique near-plane clipping applied. */
void MioPan_Ue5BuildMirrorViewProj(const float view_4x4[16],
                                   const float proj_4x4[16],
                                   float y_water,
                                   int y_down_world,
                                   float out_mirror_vp[16]);

/* Renders the procedural sky dome into an ALREADY ACTIVE scene render pass. */
void MioPan_Ue5RenderSkyDome(SDL_GPUCommandBuffer *cmd,
                             SDL_GPURenderPass *scene_pass,
                             const MioPan_Ue5FrameContext *ctx);

/* Executes Puddle SSR, GTAO-Lite, God Rays, Dual-Kawase Bloom and Katana
 * post-processing into `ctx->final_output`. Call OUTSIDE any active pass. */
void MioPan_Ue5RenderPostPasses(SDL_GPUCommandBuffer *cmd,
                                const MioPan_Ue5FrameContext *ctx);

#ifdef __cplusplus
}

namespace MioPanUe5Pipeline
{
/* Exposes all Stage 3 real-time Dear ImGui toggles and tuning sliders. */
void DrawImGuiControls();
} // namespace MioPanUe5Pipeline
#endif

#endif /* MIOPAN_UE5_PIPELINE_H */

#include "miopan_ue5_pipeline.h"

#include "../io/miopan_paths.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <cglm/cglm.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{

constexpr int kBloomMips = 3;

struct SkyVsUniforms
{
    float inv_view_proj[16];
    float depth_params[4];
};

struct SkyPsUniforms
{
    float moon_dir[4];
    float moon_color[4];
    float sky_zenith[4];
    float sky_horizon[4];
    float fog_params[4];
    float flags[4];
};

struct PuddleUniforms
{
    float view_proj[16];
    float inv_view_proj[16];
    float camera_pos[4];
    float water_params[4];
    float moon_dir[4];
    float moon_color[4];
    float render_size[4];
    float flags[4];
};

struct GtaoUniforms
{
    float render_size[4];
    float depth_params[4];
    float ao_params[4];
};

struct GodRayUniforms
{
float moon_screen_pos[4];
    float moon_color[4];
    float ray_params[4];
};

struct KawaseUniforms
{
    float texel_offset[4];
};

struct KatanaPostUniforms
{
    float inv_view_proj[16];
    float camera_pos[4];
    float fog_color[4];
    float fog_height[4];
    float bloom_params[4];
    float grade_params[4];
    float lens_params[4];
};

struct Ue5State
{
    SDL_GPUDevice *device = nullptr;
    SDL_GPUTextureFormat color_fmt = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUTextureFormat depth_fmt = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    SDL_GPUSampler *linear_clamp = nullptr;
    SDL_GPUSampler *nearest_clamp = nullptr;

    SDL_GPUShader *vs_present = nullptr;
    SDL_GPUShader *vs_sky = nullptr;
    SDL_GPUShader *ps_sky = nullptr;
    SDL_GPUShader *ps_puddle = nullptr;
    SDL_GPUShader *ps_gtao = nullptr;
    SDL_GPUShader *ps_godray = nullptr;
    SDL_GPUShader *ps_kawase_down = nullptr;
    SDL_GPUShader *ps_kawase_up = nullptr;
    SDL_GPUShader *ps_katana = nullptr;

    SDL_GPUGraphicsPipeline *pipe_sky = nullptr;
    SDL_GPUGraphicsPipeline *pipe_puddle = nullptr;
    SDL_GPUGraphicsPipeline *pipe_gtao = nullptr;
    SDL_GPUGraphicsPipeline *pipe_godray = nullptr;
    SDL_GPUGraphicsPipeline *pipe_kawase_down = nullptr;
    SDL_GPUGraphicsPipeline *pipe_kawase_up = nullptr;
    SDL_GPUGraphicsPipeline *pipe_katana = nullptr;
    Uint32 width = 0;
    Uint32 height = 0;
    Uint32 planar_w = 0;
    Uint32 planar_h = 0;
    SDL_GPUTexture *planar_tex = nullptr;
    SDL_GPUTexture *puddle_tex = nullptr;
    SDL_GPUTexture *ao_tex = nullptr;
    SDL_GPUTexture *godray_tex = nullptr;
    SDL_GPUTexture *bloom_down[kBloomMips] = {};
    SDL_GPUTexture *bloom_up[kBloomMips] = {};
    SDL_GPUTexture *black_tex = nullptr;
    SDL_GPUTexture *white_tex = nullptr;

bool dummy_uploaded = false;
    uint32_t frame_index = 0;
    MioPan_Ue5Settings cfg{};
};

Ue5State g_ue5;

void LoadDefaultSettings()
{
    MioPan_Ue5Settings &s = g_ue5.cfg;
    s.enable_sky_dome = 1;
    s.enable_puddle_ssr = 1;
    s.enable_gtao_lite = 1;
    s.enable_god_rays = 1;
    s.enable_bloom = 1;
    s.enable_katana_grade = 1;
    s.time_sec = 0.0f;
    s.water_height_y = 0.0f;
    s.wetness_strength = 0.72f;
    s.planar_weight = 0.65f;
    s.ssr_steps = 12.0f;
    s.fog_density = 0.0095f;
    s.fog_height_falloff = 0.45f;
    s.fog_max_opacity = 0.88f;
    s.fog_color[0] = 0.031f; s.fog_color[1] = 0.055f; s.fog_color[2] = 0.095f;
    s.moon_dir[0] = 0.35f; s.moon_dir[1] = -0.62f; s.moon_dir[2] = 0.70f;
    s.moon_color[0] = 0.72f; s.moon_color[1] = 0.82f; s.moon_color[2] = 1.00f;
    s.moon_intensity = 0.90f;
    s.cloud_coverage = 0.56f;
    s.star_intensity = 0.45f;
    s.ao_intensity = 0.72f;
    s.bloom_intensity = 0.42f;
    s.bloom_threshold = 0.78f;
    s.god_ray_intensity = 0.32f;
    s.exposure = 1.08f;
    s.bleach_bypass = 0.46f;
    s.saturation = 0.84f;
    s.contrast = 1.10f;
    s.film_grain = 0.025f;
    s.barrel_distortion = 0.025f;
    s.chroma_aberration = 0.0012f;
    s.vignette = 0.38f;
    s.ghost_proximity = 0.0f;
    s.y_down_world = 1;
    s.reversed_z = 1;
}

SDL_GPUShader *LoadShader(const char *stem, SDL_GPUShaderStage stage,
                          uint32_t num_samplers, uint32_t num_uniforms)
{
    const SDL_GPUShaderFormat supported = SDL_GetGPUShaderFormats(g_ue5.device);
    const char *dir = nullptr;
    const char *ext = nullptr;
    SDL_GPUShaderFormat fmt = SDL_GPU_SHADERFORMAT_INVALID;
    const char *entry = "main";
    if ((supported & SDL_GPU_SHADERFORMAT_SPIRV) != 0)
    {
        dir = "spirv"; ext = "spv"; fmt = SDL_GPU_SHADERFORMAT_SPIRV;
        }
    else if ((supported & SDL_GPU_SHADERFORMAT_DXIL) != 0)
    {
        dir = "dxil"; ext = "dxil"; fmt = SDL_GPU_SHADERFORMAT_DXIL;
    }
    else if ((supported & SDL_GPU_SHADERFORMAT_MSL) != 0)
    {
        dir = "msl"; ext = "msl"; fmt = SDL_GPU_SHADERFORMAT_MSL; entry = "main0";
    }
    else
    {
        SDL_Log("MioPan UE5: no supported shader format for %s", stem);
        return nullptr;
    }

    char rel[256];
    std::snprintf(rel, sizeof(rel), "resources/shaders/%s/%s.%s", dir, stem, ext);
    char full[1024];
    if (MioPan_PathResolveAsset(rel, full, sizeof(full)) == 0)
    {
        SDL_Log("MioPan UE5: missing shader %s", rel);
        return nullptr;
    }
    size_t code_size = 0;
    void *code = SDL_LoadFile(full, &code_size);
    if (code == nullptr || code_size == 0)
    {
        SDL_Log("MioPan UE5: failed to read shader %s: %s", full, SDL_GetError());
        if (code != nullptr)
        {
            SDL_free(code);
        }
        return nullptr;
    }
    SDL_GPUShaderCreateInfo info{};
    info.code_size = code_size;
    info.code = static_cast<const Uint8 *>(code);
    info.entrypoint = entry;
    info.format = fmt;
    info.stage = stage;
    info.num_samplers = num_samplers;
    info.num_uniform_buffers = num_uniforms;
    SDL_GPUShader *shader = SDL_CreateGPUShader(g_ue5.device, &info);
    if (shader == nullptr)
    {
        SDL_Log("MioPan UE5: SDL_CreateGPUShader failed for %s: %s",
                rel, SDL_GetError());
    }
    SDL_free(code);
    return shader;
}

SDL_GPUGraphicsPipeline *CreateFullscreenPipeline(SDL_GPUShader *vs,
                                                  SDL_GPUShader *ps,
                                                  SDL_GPUTextureFormat color_fmt,
                                                  SDL_GPUTextureFormat depth_fmt,
                                                  bool depth_test)
{
    if (vs == nullptr || ps == nullptr)
    {
        return nullptr;
    }
    SDL_GPUColorTargetDescription color_desc{};
    color_desc.format = color_fmt;
    SDL_GPUGraphicsPipelineTargetInfo target{};
    target.color_target_descriptions = &color_desc;
    target.num_color_targets = 1;
    target.depth_stencil_format = depth_fmt;
    target.has_depth_stencil_target = depth_test && (depth_fmt != SDL_GPU_TEXTUREFORMAT_INVALID);

    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vs;
    info.fragment_shader = ps;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    info.depth_stencil_state.enable_depth_test = depth_test;
    info.depth_stencil_state.enable_depth_write = false;
    info.depth_stencil_state.compare_op = g_ue5.cfg.reversed_z
                                              ? SDL_GPU_COMPAREOP_GREATER_OR_EQUAL
                                              : SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    info.target_info = target;
    return SDL_CreateGPUGraphicsPipeline(g_ue5.device, &info);
}

SDL_GPUTexture *CreateRenderTarget(Uint32 w, Uint32 h, SDL_GPUTextureFormat fmt)
{
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = fmt;
    info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = std::max<Uint32>(1, w);
    info.height = std::max<Uint32>(1, h);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    return SDL_CreateGPUTexture(g_ue5.device, &info);
}

void ReleaseTargets()
{
    if (g_ue5.device == nullptr)
    {
        return;
    }
    auto release = [](SDL_GPUTexture *&t) {
        if (t != nullptr)
        {
            SDL_ReleaseGPUTexture(g_ue5.device, t);
            t = nullptr;
        }
    };
    release(g_ue5.planar_tex);
    release(g_ue5.puddle_tex);
    release(g_ue5.ao_tex);
    release(g_ue5.godray_tex);
    for (int i = 0; i < kBloomMips; ++i)
    {
        release(g_ue5.bloom_down[i]);
        release(g_ue5.bloom_up[i]);
    }
    g_ue5.width = 0;
    g_ue5.height = 0;
    g_ue5.planar_w = 0;
    g_ue5.planar_h = 0;
}

void EnsureTargets(Uint32 w, Uint32 h)
{
    if (g_ue5.width == w && g_ue5.height == h && g_ue5.puddle_tex != nullptr)
    {
        return;
    }
    ReleaseTargets();
    g_ue5.width = std::max<Uint32>(1, w);
    g_ue5.height = std::max<Uint32>(1, h);
    g_ue5.planar_w = std::max<Uint32>(1, g_ue5.width / 2);
    g_ue5.planar_h = std::max<Uint32>(1, g_ue5.height / 2);
    g_ue5.planar_tex = CreateRenderTarget(g_ue5.planar_w, g_ue5.planar_h, g_ue5.color_fmt);
    g_ue5.puddle_tex = CreateRenderTarget(g_ue5.width, g_ue5.height, g_ue5.color_fmt);
    g_ue5.ao_tex = CreateRenderTarget(g_ue5.planar_w, g_ue5.planar_h, g_ue5.color_fmt);
    g_ue5.godray_tex = CreateRenderTarget(g_ue5.planar_w, g_ue5.planar_h, g_ue5.color_fmt);
    Uint32 mw = g_ue5.planar_w;
    Uint32 mh = g_ue5.planar_h;
    for (int i = 0; i < kBloomMips; ++i)
    {
        g_ue5.bloom_down[i] = CreateRenderTarget(mw, mh, g_ue5.color_fmt);
        g_ue5.bloom_up[i] = CreateRenderTarget(mw, mh, g_ue5.color_fmt);
        mw = std::max<Uint32>(1, mw / 2);
        mh = std::max<Uint32>(1, mh / 2);
    }
}

void EnsureDummyTextures(SDL_GPUCommandBuffer *cmd)
{
    if (g_ue5.dummy_uploaded || g_ue5.device == nullptr)
    {
        return;
    }
    auto make_tex = [](const unsigned char px[4], SDL_GPUCopyPass *copy) -> SDL_GPUTexture * {
        SDL_GPUTexture *t = CreateRenderTarget(1, 1, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        SDL_GPUTransferBufferCreateInfo tbinfo{};
        tbinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        tbinfo.size = 4;
        SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(g_ue5.device, &tbinfo);
        void *mapped = tb ? SDL_MapGPUTransferBuffer(g_ue5.device, tb, false) : nullptr;
        if (t != nullptr && mapped != nullptr)
        {
            std::memcpy(mapped, px, 4);
            SDL_UnmapGPUTransferBuffer(g_ue5.device, tb);
            SDL_GPUTextureTransferInfo src{};
            src.transfer_buffer = tb;
            SDL_GPUTextureRegion dst{};
            dst.texture = t; dst.w = 1; dst.h = 1; dst.d = 1;
            SDL_UploadToGPUTexture(copy, &src, &dst, false);
        }
        if (tb != nullptr)
        {
            SDL_ReleaseGPUTransferBuffer(g_ue5.device, tb);
        }
        return t;
    };
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    if (copy != nullptr)
    {
        const unsigned char black[4] = {0, 0, 0, 255};
        const unsigned char white[4] = {255, 255, 255, 255};
        g_ue5.black_tex = make_tex(black, copy);
        g_ue5.white_tex = make_tex(white, copy);
        SDL_EndGPUCopyPass(copy);
        g_ue5.dummy_uploaded = true;
    }
}

void RunFullscreenPass(SDL_GPUCommandBuffer *cmd,
                       SDL_GPUTexture *target,
                       SDL_GPUGraphicsPipeline *pipe,
                       const SDL_GPUTextureSamplerBinding *bindings,
                       Uint32 num_bindings,
                       const void *uniform_data,
                       Uint32 uniform_size)
{
    if (target == nullptr || pipe == nullptr)
    {
        return;
    }
    SDL_GPUColorTargetInfo color_info{};
    color_info.texture = target;
    color_info.load_op = SDL_GPU_LOADOP_DONT_CARE;
    color_info.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &color_info, 1, nullptr);
    if (pass == nullptr)
    {
        return;
    }
    SDL_BindGPUGraphicsPipeline(pass, pipe);
    if (num_bindings > 0 && bindings != nullptr)
    {
        SDL_BindGPUFragmentSamplers(pass, 0, bindings, num_bindings);
    }
    if (uniform_data != nullptr && uniform_size > 0)
    {
        SDL_PushGPUFragmentUniformData(cmd, 0, uniform_data, uniform_size);
    }
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
}

} // namespace

extern "C" {

int MioPan_Ue5Init(SDL_GPUDevice *device,
SDL_GPUTextureFormat color_format,
                   SDL_GPUTextureFormat depth_format)
{
    MioPan_Ue5Shutdown();
    LoadDefaultSettings();
    if (device == nullptr)
    {
        return 0;
    }
    g_ue5.device = device;
    g_ue5.color_fmt = color_format;
    g_ue5.depth_fmt = depth_format;

    SDL_GPUSamplerCreateInfo lin{};
    lin.min_filter = SDL_GPU_FILTER_LINEAR;
    lin.mag_filter = SDL_GPU_FILTER_LINEAR;
    lin.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    lin.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    lin.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    lin.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    g_ue5.linear_clamp = SDL_CreateGPUSampler(device, &lin);

    SDL_GPUSamplerCreateInfo near_s = lin;
    near_s.min_filter = SDL_GPU_FILTER_NEAREST;
    near_s.mag_filter = SDL_GPU_FILTER_NEAREST;
    near_s.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    g_ue5.nearest_clamp = SDL_CreateGPUSampler(device, &near_s);

    if (g_ue5.linear_clamp == nullptr || g_ue5.nearest_clamp == nullptr)
    {
        SDL_Log("MioPan UE5: failed to create samplers: %s", SDL_GetError());
        MioPan_Ue5Shutdown();
        return 0;
    }

    g_ue5.vs_present = LoadShader("present.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
    g_ue5.ps_katana = LoadShader("miopan_post_katana.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 5, 1);
    g_ue5.pipe_katana = CreateFullscreenPipeline(g_ue5.vs_present, g_ue5.ps_katana, color_format, SDL_GPU_TEXTUREFORMAT_INVALID, false);
    if (g_ue5.pipe_katana == nullptr)
    {
        SDL_Log("MioPan UE5: failed to initialize required Katana post pipeline: %s", SDL_GetError());
        MioPan_Ue5Shutdown();
        return 0;
    }

    g_ue5.vs_sky = LoadShader("miopan_sky_dome.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    g_ue5.ps_sky = LoadShader("miopan_sky_dome.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    g_ue5.ps_puddle = LoadShader("miopan_puddle_ssr.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 1);
    g_ue5.ps_gtao = LoadShader("miopan_gtao_lite.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    g_ue5.ps_godray = LoadShader("miopan_volumetric_moon.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 1);
    g_ue5.ps_kawase_down = LoadShader("miopan_kawase_down.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    g_ue5.ps_kawase_up = LoadShader("miopan_kawase_up.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);

    g_ue5.pipe_sky = CreateFullscreenPipeline(g_ue5.vs_sky, g_ue5.ps_sky, color_format, depth_format, true);
    if (g_ue5.pipe_sky == nullptr)
    {
        SDL_Log("MioPan UE5: WARNING sky dome pipeline unavailable, skipping feature.");
    }
    g_ue5.pipe_puddle = CreateFullscreenPipeline(g_ue5.vs_present, g_ue5.ps_puddle, color_format, SDL_GPU_TEXTUREFORMAT_INVALID, false);
    if (g_ue5.pipe_puddle == nullptr)
    {
        SDL_Log("MioPan UE5: WARNING puddle SSR pipeline unavailable, skipping feature.");
    }
    g_ue5.pipe_gtao = CreateFullscreenPipeline(g_ue5.vs_present, g_ue5.ps_gtao, color_format, SDL_GPU_TEXTUREFORMAT_INVALID, false);
    if (g_ue5.pipe_gtao == nullptr)
    {
        SDL_Log("MioPan UE5: WARNING GTAO-Lite pipeline unavailable, skipping feature.");
    }
    g_ue5.pipe_godray = CreateFullscreenPipeline(g_ue5.vs_present, g_ue5.ps_godray, color_format, SDL_GPU_TEXTUREFORMAT_INVALID, false);
    if (g_ue5.pipe_godray == nullptr)
    {
        SDL_Log("MioPan UE5: WARNING volumetric moon ray pipeline unavailable, skipping feature.");
    }
    g_ue5.pipe_kawase_down = CreateFullscreenPipeline(g_ue5.vs_present, g_ue5.ps_kawase_down, color_format, SDL_GPU_TEXTUREFORMAT_INVALID, false);
    g_ue5.pipe_kawase_up = CreateFullscreenPipeline(g_ue5.vs_present, g_ue5.ps_kawase_up, color_format, SDL_GPU_TEXTUREFORMAT_INVALID, false);
    if (g_ue5.pipe_kawase_down == nullptr || g_ue5.pipe_kawase_up == nullptr)
    {
        SDL_Log("MioPan UE5: WARNING bloom pipeline unavailable, skipping feature.");
    }
    return 1;
}

void MioPan_Ue5Shutdown(void)
{
    ReleaseTargets();
    if (g_ue5.device != nullptr)
    {
        auto rel_p = [](SDL_GPUGraphicsPipeline *&p) { if (p) { SDL_ReleaseGPUGraphicsPipeline(g_ue5.device, p); p = nullptr; } };
        auto rel_s = [](SDL_GPUShader *&s) { if (s) { SDL_ReleaseGPUShader(g_ue5.device, s); s = nullptr; } };
        auto rel_t = [](SDL_GPUTexture *&t) { if (t) { SDL_ReleaseGPUTexture(g_ue5.device, t); t = nullptr; } };
        rel_p(g_ue5.pipe_sky); rel_p(g_ue5.pipe_puddle); rel_p(g_ue5.pipe_gtao);
        rel_p(g_ue5.pipe_godray); rel_p(g_ue5.pipe_kawase_down);
        rel_p(g_ue5.pipe_kawase_up); rel_p(g_ue5.pipe_katana);
        rel_s(g_ue5.vs_present); rel_s(g_ue5.vs_sky); rel_s(g_ue5.ps_sky);
        rel_s(g_ue5.ps_puddle); rel_s(g_ue5.ps_gtao); rel_s(g_ue5.ps_godray);
        rel_s(g_ue5.ps_kawase_down); rel_s(g_ue5.ps_kawase_up); rel_s(g_ue5.ps_katana);
        rel_t(g_ue5.black_tex); rel_t(g_ue5.white_tex);
        if (g_ue5.linear_clamp) { SDL_ReleaseGPUSampler(g_ue5.device, g_ue5.linear_clamp); }
        if (g_ue5.nearest_clamp) { SDL_ReleaseGPUSampler(g_ue5.device, g_ue5.nearest_clamp); }
    }
    g_ue5 = Ue5State{};
}

void MioPan_Ue5SetSettings(const MioPan_Ue5Settings *settings)
{
    if (settings != nullptr)
    {
        g_ue5.cfg = *settings;
    }
}

void MioPan_Ue5GetSettings(MioPan_Ue5Settings *out_settings)
{
    if (out_settings != nullptr)
    {
        *out_settings = g_ue5.cfg;
    }
}
SDL_GPUTexture *MioPan_Ue5GetPlanarTarget(Uint32 scene_w, Uint32 scene_h)
{
    if (g_ue5.device == nullptr)
    {
        return nullptr;
    }
    EnsureTargets(scene_w, scene_h);
    return g_ue5.planar_tex;
}

void MioPan_Ue5BuildMirrorViewProj(const float view_4x4[16],
                                   const float proj_4x4[16],
                                   float y_water,
                                   int y_down_world,
                                   float out_mirror_vp[16])
{
    mat4 view, proj, refl, mirrored_view, vp;
    std::memcpy(&view[0][0], view_4x4, sizeof(float) * 16u);
    std::memcpy(&proj[0][0], proj_4x4, sizeof(float) * 16u);
    glm_mat4_identity(refl);
    refl[1][1] = -1.0f;
    refl[3][1] = 2.0f * y_water;
    glm_mat4_mul(view, refl, mirrored_view);

    // Lengyel oblique near-plane clip in view space (plane normal points up).
    const float ny = y_down_world ? -1.0f : 1.0f;
    vec4 world_plane = {0.0f, ny, 0.0f, -ny * y_water};
    mat4 inv_t;
    glm_mat4_inv(mirrored_view, inv_t);
    glm_mat4_transpose(inv_t);
    vec4 view_plane;
    glm_mat4_mulv(inv_t, world_plane, view_plane);
    vec4 q = {
        ((view_plane[0] > 0.0f ? 1.0f : -1.0f) + proj[2][0]) / std::max(std::fabs(proj[0][0]), 1e-4f),
        ((view_plane[1] > 0.0f ? 1.0f : -1.0f) + proj[2][1]) / std::max(std::fabs(proj[1][1]), 1e-4f),
        -1.0f,
        (1.0f + proj[2][2]) / std::max(std::fabs(proj[3][2]), 1e-4f),
    };
    const float denom = glm_vec4_dot(view_plane, q);
    if (std::fabs(denom) > 1e-5f)
    {
        vec4 c;
        glm_vec4_scale(view_plane, 2.0f / denom, c);
        proj[0][2] = c[0];
        proj[1][2] = c[1];
        proj[2][2] = c[2] + 1.0f;
        proj[3][2] = c[3];
    }
    glm_mat4_mul(proj, mirrored_view, vp);
    std::memcpy(out_mirror_vp, &vp[0][0], sizeof(float) * 16u);
}

void MioPan_Ue5RenderSkyDome(SDL_GPUCommandBuffer *cmd,
                             SDL_GPURenderPass *scene_pass,
                             const MioPan_Ue5FrameContext *ctx)
{
    if (!g_ue5.cfg.enable_sky_dome || cmd == nullptr || scene_pass == nullptr ||
        ctx == nullptr || g_ue5.pipe_sky == nullptr)
    {
        return;
    }
    SkyVsUniforms vs{};
    std::memcpy(vs.inv_view_proj, ctx->inv_view_proj, sizeof(vs.inv_view_proj));
    vs.depth_params[0] = g_ue5.cfg.reversed_z ? 0.0f : 1.0f;

    SkyPsUniforms ps{};
    std::memcpy(ps.moon_dir, g_ue5.cfg.moon_dir, 12);
    ps.moon_dir[3] = g_ue5.cfg.moon_intensity;
    std::memcpy(ps.moon_color, g_ue5.cfg.moon_color, 12);
    ps.moon_color[3] = 0.028f;
    ps.sky_zenith[0] = 0.012f; ps.sky_zenith[1] = 0.024f; ps.sky_zenith[2] = 0.052f;
    ps.sky_zenith[3] = g_ue5.cfg.time_sec;
    ps.sky_horizon[0] = g_ue5.cfg.fog_color[0];
    ps.sky_horizon[1] = g_ue5.cfg.fog_color[1];
    ps.sky_horizon[2] = g_ue5.cfg.fog_color[2];
    ps.sky_horizon[3] = g_ue5.cfg.cloud_coverage;
    std::memcpy(ps.fog_params, g_ue5.cfg.fog_color, 12);
    ps.fog_params[3] = g_ue5.cfg.fog_density;
    ps.flags[0] = g_ue5.cfg.y_down_world ? 1.0f : 0.0f;
    ps.flags[1] = g_ue5.cfg.star_intensity;

    SDL_BindGPUGraphicsPipeline(scene_pass, g_ue5.pipe_sky);
    SDL_PushGPUVertexUniformData(cmd, 0, &vs, sizeof(vs));
    SDL_PushGPUFragmentUniformData(cmd, 0, &ps, sizeof(ps));
    SDL_DrawGPUPrimitives(scene_pass, 3, 1, 0, 0);
}

void MioPan_Ue5RenderPostPasses(SDL_GPUCommandBuffer *cmd,
                                const MioPan_Ue5FrameContext *ctx)
{
    if (cmd == nullptr || ctx == nullptr || ctx->scene_color == nullptr ||
        ctx->scene_depth == nullptr || ctx->final_output == nullptr)
    {
        return;
    }
    EnsureDummyTextures(cmd);
    EnsureTargets(ctx->width, ctx->height);
    g_ue5.frame_index++;

    SDL_GPUTexture *working_color = ctx->scene_color;
    if (g_ue5.cfg.enable_puddle_ssr && g_ue5.pipe_puddle != nullptr)
    {
        PuddleUniforms pu{};
        std::memcpy(pu.view_proj, ctx->view_proj, sizeof(pu.view_proj));
        std::memcpy(pu.inv_view_proj, ctx->inv_view_proj, sizeof(pu.inv_view_proj));
        std::memcpy(pu.camera_pos, ctx->camera_pos, 12);
        pu.camera_pos[3] = g_ue5.cfg.time_sec;
        pu.water_params[0] = g_ue5.cfg.water_height_y;
        pu.water_params[1] = g_ue5.cfg.wetness_strength;
        pu.water_params[2] = g_ue5.cfg.ssr_steps;
        pu.water_params[3] = g_ue5.cfg.planar_weight;
        std::memcpy(pu.moon_dir, g_ue5.cfg.moon_dir, 12);
        pu.moon_dir[3] = g_ue5.cfg.moon_intensity;
        std::memcpy(pu.moon_color, g_ue5.cfg.moon_color, 12);
        pu.moon_color[3] = 0.02f;
        pu.render_size[0] = (float)ctx->width;
        pu.render_size[1] = (float)ctx->height;
        pu.render_size[2] = 1.0f / std::max(1.0f, (float)ctx->width);
        pu.render_size[3] = 1.0f / std::max(1.0f, (float)ctx->height);
        pu.flags[0] = g_ue5.cfg.y_down_world ? 1.0f : 0.0f;
        pu.flags[1] = g_ue5.cfg.reversed_z ? 1.0f : 0.0f;
        const SDL_GPUTextureSamplerBinding binds[3] = {
            {ctx->scene_color, g_ue5.linear_clamp},
            {g_ue5.planar_tex, g_ue5.linear_clamp},
            {ctx->scene_depth, g_ue5.nearest_clamp},
        };
        RunFullscreenPass(cmd, g_ue5.puddle_tex, g_ue5.pipe_puddle,
                          binds, 3, &pu, sizeof(pu));
        working_color = g_ue5.puddle_tex;
    }

    SDL_GPUTexture *ao_srv = g_ue5.white_tex;
    if (g_ue5.cfg.enable_gtao_lite && g_ue5.pipe_gtao != nullptr)
    {
        GtaoUniforms au{};
        au.render_size[0] = (float)g_ue5.planar_w;
        au.render_size[1] = (float)g_ue5.planar_h;
        au.render_size[2] = 1.0f / std::max(1.0f, (float)g_ue5.planar_w);
        au.render_size[3] = 1.0f / std::max(1.0f, (float)g_ue5.planar_h);
        au.depth_params[0] = std::max(0.05f, ctx->near_plane_m);
        au.depth_params[1] = std::max(10.0f, ctx->far_plane_m);
        au.depth_params[2] = g_ue5.cfg.reversed_z ? 1.0f : 0.0f;
        au.depth_params[3] = 10.0f;
        au.ao_params[0] = g_ue5.cfg.ao_intensity;
        au.ao_params[1] = 0.08f;
        au.ao_params[2] = 1.25f;
        au.ao_params[3] = (float)(g_ue5.frame_index & 7u) * 0.125f;
        const SDL_GPUTextureSamplerBinding bind{ctx->scene_depth, g_ue5.nearest_clamp};
        RunFullscreenPass(cmd, g_ue5.ao_tex, g_ue5.pipe_gtao,
                          &bind, 1, &au, sizeof(au));
        ao_srv = g_ue5.ao_tex;
    }

    SDL_GPUTexture *ray_srv = g_ue5.black_tex;
    if (g_ue5.cfg.enable_god_rays && g_ue5.pipe_godray != nullptr && ctx->moon_visible > 0.01f)
    {
        GodRayUniforms ru{};
        ru.moon_screen_pos[0] = ctx->moon_screen_uv[0];
        ru.moon_screen_pos[1] = ctx->moon_screen_uv[1];
        ru.moon_screen_pos[2] = ctx->moon_visible;
        ru.moon_screen_pos[3] = g_ue5.cfg.reversed_z ? 1.0f : 0.0f;
        std::memcpy(ru.moon_color, g_ue5.cfg.moon_color, 12);
        ru.moon_color[3] = g_ue5.cfg.moon_intensity;
        ru.ray_params[0] = 0.85f;
        ru.ray_params[1] = 0.45f;
        ru.ray_params[2] = 0.94f;
        ru.ray_params[3] = 0.95f;
        const SDL_GPUTextureSamplerBinding binds[2] = {
            {working_color, g_ue5.linear_clamp},
            {ctx->scene_depth, g_ue5.nearest_clamp},
        };
        RunFullscreenPass(cmd, g_ue5.godray_tex, g_ue5.pipe_godray,
                          binds, 2, &ru, sizeof(ru));
        ray_srv = g_ue5.godray_tex;
    }

    SDL_GPUTexture *bloom_srv = g_ue5.black_tex;
    if (g_ue5.cfg.enable_bloom && g_ue5.pipe_kawase_down != nullptr && g_ue5.pipe_kawase_up != nullptr)
    {
        Uint32 mip_w[kBloomMips] = {};
        Uint32 mip_h[kBloomMips] = {};
        Uint32 mw = g_ue5.planar_w;
        Uint32 mh = g_ue5.planar_h;
        for (int i = 0; i < kBloomMips; ++i)
        {
            mip_w[i] = mw;
            mip_h[i] = mh;
            mw = std::max<Uint32>(1, mw / 2);
            mh = std::max<Uint32>(1, mh / 2);
        }

        SDL_GPUTexture *src = working_color;
        Uint32 sw = g_ue5.width;
        Uint32 sh = g_ue5.height;
        for (int i = 0; i < kBloomMips; ++i)
        {
            KawaseUniforms ku{};
            ku.texel_offset[0] = 1.0f / std::max(1.0f, (float)sw);
            ku.texel_offset[1] = 1.0f / std::max(1.0f, (float)sh);
            ku.texel_offset[2] = (i == 0) ? g_ue5.cfg.bloom_threshold : 0.0f;
            ku.texel_offset[3] = 0.25f;
            const SDL_GPUTextureSamplerBinding bind{src, g_ue5.linear_clamp};
            RunFullscreenPass(cmd, g_ue5.bloom_down[i], g_ue5.pipe_kawase_down,
                              &bind, 1, &ku, sizeof(ku));
            src = g_ue5.bloom_down[i];
            sw = mip_w[i];
            sh = mip_h[i];
        }

        SDL_GPUTexture *up_src = g_ue5.bloom_down[kBloomMips - 1];
        for (int i = kBloomMips - 1; i > 0; --i)
        {
            KawaseUniforms ku{};
            ku.texel_offset[0] = 1.0f / std::max(1.0f, (float)mip_w[i]);
            ku.texel_offset[1] = 1.0f / std::max(1.0f, (float)mip_h[i]);
            ku.texel_offset[2] = 1.0f;
            const SDL_GPUTextureSamplerBinding bind{up_src, g_ue5.linear_clamp};
            RunFullscreenPass(cmd, g_ue5.bloom_up[i - 1], g_ue5.pipe_kawase_up,
                              &bind, 1, &ku, sizeof(ku));
            up_src = g_ue5.bloom_up[i - 1];
        }
        bloom_srv = up_src;
    }

    KatanaPostUniforms kp{};
    std::memcpy(kp.inv_view_proj, ctx->inv_view_proj, sizeof(kp.inv_view_proj));
    std::memcpy(kp.camera_pos, ctx->camera_pos, 12);
    kp.camera_pos[3] = g_ue5.cfg.time_sec;
    std::memcpy(kp.fog_color, g_ue5.cfg.fog_color, 12);
    kp.fog_color[3] = g_ue5.cfg.fog_density;
    kp.fog_height[0] = g_ue5.cfg.water_height_y;
    kp.fog_height[1] = g_ue5.cfg.fog_height_falloff;
    kp.fog_height[2] = g_ue5.cfg.fog_max_opacity;
    kp.fog_height[3] = g_ue5.cfg.reversed_z ? 1.0f : 0.0f;
    kp.bloom_params[0] = g_ue5.cfg.enable_bloom ? g_ue5.cfg.bloom_intensity : 0.0f;
    kp.bloom_params[1] = g_ue5.cfg.enable_god_rays ? g_ue5.cfg.god_ray_intensity : 0.0f;
    kp.bloom_params[2] = g_ue5.cfg.enable_gtao_lite ? g_ue5.cfg.ao_intensity : 0.0f;
    kp.bloom_params[3] = g_ue5.cfg.exposure;
    kp.grade_params[0] = g_ue5.cfg.enable_katana_grade ? g_ue5.cfg.bleach_bypass : 0.0f;
    kp.grade_params[1] = g_ue5.cfg.enable_katana_grade ? g_ue5.cfg.saturation : 1.0f;
    kp.grade_params[2] = g_ue5.cfg.enable_katana_grade ? g_ue5.cfg.contrast : 1.0f;
    kp.grade_params[3] = g_ue5.cfg.film_grain;
    kp.lens_params[0] = g_ue5.cfg.barrel_distortion;
    kp.lens_params[1] = g_ue5.cfg.chroma_aberration;
    kp.lens_params[2] = g_ue5.cfg.ghost_proximity;
    kp.lens_params[3] = g_ue5.cfg.vignette;

    const SDL_GPUTextureSamplerBinding final_binds[5] = {
        {working_color, g_ue5.linear_clamp},
        {bloom_srv, g_ue5.linear_clamp},
        {ao_srv, g_ue5.linear_clamp},
        {ray_srv, g_ue5.linear_clamp},
        {ctx->scene_depth, g_ue5.nearest_clamp},
    };
    RunFullscreenPass(cmd, ctx->final_output, g_ue5.pipe_katana,
                      final_binds, 5, &kp, sizeof(kp));
}

} // extern "C"

namespace MioPanUe5Pipeline
{

void DrawImGuiControls()
{
    MioPan_Ue5Settings &s = g_ue5.cfg;
    bool sky = s.enable_sky_dome != 0;
    bool ssr = s.enable_puddle_ssr != 0;
    bool ao = s.enable_gtao_lite != 0;
    bool rays = s.enable_god_rays != 0;
    bool bloom = s.enable_bloom != 0;
    bool grade = s.enable_katana_grade != 0;
    if (ImGui::Checkbox("Procedural Sky Dome", &sky)) { s.enable_sky_dome = sky ? 1 : 0; }
    if (ImGui::Checkbox("Planar Reflection + SSR", &ssr)) { s.enable_puddle_ssr = ssr ? 1 : 0; }
    if (ImGui::Checkbox("GTAO-Lite", &ao)) { s.enable_gtao_lite = ao ? 1 : 0; }
    if (ImGui::Checkbox("Volumetric Moon Rays", &rays)) { s.enable_god_rays = rays ? 1 : 0; }
    if (ImGui::Checkbox("Dual-Kawase Bloom", &bloom)) { s.enable_bloom = bloom ? 1 : 0; }
    if (ImGui::Checkbox("Katana Bleach-Bypass + ACES", &grade)) { s.enable_katana_grade = grade ? 1 : 0; }
    ImGui::SliderFloat("Fog Density", &s.fog_density, 0.0f, 0.04f, "%.4f");
    ImGui::SliderFloat("Wetness", &s.wetness_strength, 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("Bloom", &s.bloom_intensity, 0.0f, 1.5f, "%.2f");
    ImGui::SliderFloat("God Rays", &s.god_ray_intensity, 0.0f, 1.2f, "%.2f");
    ImGui::SliderFloat("Bleach Bypass", &s.bleach_bypass, 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("Film Grain", &s.film_grain, 0.0f, 0.08f, "%.3f");
    ImGui::SliderFloat("Barrel Distortion", &s.barrel_distortion, 0.0f, 0.08f, "%.3f");
}

} // namespace MioPanUe5Pipeline

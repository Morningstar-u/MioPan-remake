from pathlib import Path

found = list(Path(".").rglob("miopan_renderer.cpp"))
if len(found) != 1:
    raise RuntimeError(f"Expected 1 miopan_renderer.cpp, found {found}")
path = found[0]
raw = path.read_bytes().decode("utf-8")
crlf = "\r\n" in raw
text = raw.replace("\r\n", "\n")

if "miopan_ue5_pipeline.h" in text:
    print(f"SKIP {path}: already patched")
    raise SystemExit(0)

def apply(name, old, new):
    global text
    n = text.count(old)
    if n != 1:
        raise RuntimeError(f"miopan_renderer.cpp [{name}] cocok {n}x (harus 1x)!")
    text = text.replace(old, new, 1)
    print(f"OK [{name}]")

UE5_CTX = (
    "void FillUe5FrameContext(MioPan_Ue5FrameContext *out, SDL_GPUTexture *scene_color,\n"
    "                         SDL_GPUTexture *scene_depth, SDL_GPUTexture *final_output,\n"
    "                         Uint32 render_width, Uint32 render_height)\n{\n"
    "    if (out == nullptr) return;\n    *out = {};\n"
    "    out->width = render_width;\n    out->height = render_height;\n"
    "    out->scene_color = scene_color;\n    out->scene_depth = scene_depth;\n"
    "    out->final_output = final_output;\n    out->near_plane_m = 0.2f;\n    out->far_plane_m = 130.0f;\n"
    "    out->moon_screen_uv[0] = 0.5f;\n    out->moon_screen_uv[1] = 0.5f;\n    out->moon_visible = 0.0f;\n"
    "    if (!g_3d_camera_valid)\n    {\n"
    "        out->view_proj[0] = out->view_proj[5] = out->view_proj[10] = out->view_proj[15] = 1.0f;\n"
    "        out->inv_view_proj[0] = out->inv_view_proj[5] = out->inv_view_proj[10] = out->inv_view_proj[15] = 1.0f;\n"
    "        return;\n    }\n"
    "    double eye[3]; ViewMatrixEye(g_3d_view, eye);\n"
    "    out->camera_pos[0] = (float)eye[0]; out->camera_pos[1] = (float)eye[1]; out->camera_pos[2] = (float)eye[2];\n"
    "    std::memcpy(out->view_proj, g_3d_view_projection, sizeof(out->view_proj));\n"
    "    double vp_d[16], inv_vp_d[16];\n"
    "    for (int i = 0; i < 16; i++) vp_d[i] = (double)g_3d_view_projection[i];\n"
    "    if (InvertMatrix4(vp_d, inv_vp_d)) for (int i = 0; i < 16; i++) out->inv_view_proj[i] = (float)inv_vp_d[i];\n"
    "    const float *p = g_3d_projection;\n"
    "    if (p[2] == 0.0f && p[6] == 0.0f && p[3] == 0.0f && p[7] == 0.0f && p[11] == 1.0f && p[15] == 0.0f && p[10] < 0.0f && p[14] > 0.0f)\n"
    "    {\n        const float near_w = p[14] / (1.0f - p[10]); const float far_w = -p[14] / p[10];\n"
    "        if (std::isfinite(near_w) && std::isfinite(far_w) && near_w > 0.0f && far_w > near_w)\n"
    "        { out->near_plane_m = near_w * 0.002f; out->far_plane_m = far_w * 0.002f; }\n    }\n}\n\n"
)
TEX_NEW = (
    "    int tex_w = 1 << tex0->TW; int tex_h = 1 << tex0->TH;\n"
    "    std::vector<unsigned char> rgba = MioPan::GS::TakeDownloadedTexture();\n"
    "    unsigned char *override_rgba = nullptr; int override_w = 0, override_h = 0;\n"
    "    if (MioPan_TexOverrideProcessRgba(hash, rgba.data(), tex_w, tex_h, &override_rgba, &override_w, &override_h) != 0 && override_rgba != nullptr)\n"
    "    {\n        if (override_w > 0 && override_h > 0 && (size_t)override_w <= std::numeric_limits<size_t>::max() / 4u / (size_t)override_h)\n"
    "        { const size_t n = (size_t)override_w * (size_t)override_h * 4u; rgba.assign(override_rgba, override_rgba + n); tex_w = override_w; tex_h = override_h; }\n"
    "        MioPan_TexOverrideFreeBuffer(override_rgba);\n    }\n"
    "    TextureEntry *entry = CreatePendingTexture(hash, tex_w, tex_h, std::move(rgba));"
)
DEPTH_OLD = "    SDL_GPUTextureCreateInfo info{};\n    info.type = SDL_GPU_TEXTURETYPE_2D;\n    info.format = g_depth_format;\n    info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;\n    info.width = width;"
DEPTH_NEW = (
    "    SDL_GPUTextureUsageFlags depth_usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;\n"
    "    if (sample_count <= 1 && SDL_GPUTextureSupportsFormat(g_device, g_depth_format, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER))\n"
    "        depth_usage |= SDL_GPU_TEXTUREUSAGE_SAMPLER;\n"
    "    SDL_GPUTextureCreateInfo info{};\n    info.type = SDL_GPU_TEXTURETYPE_2D;\n    info.format = g_depth_format;\n    info.usage = depth_usage;\n    info.width = width;"
)
BRIDGE = (
    "\nint MioPan_RendererGet3DCamera(float out_view[16], float out_projection[16], float out_view_projection[16])\n{\n"
    "    if (!g_3d_camera_valid) return 0;\n"
    "    if (out_view != nullptr) std::memcpy(out_view, g_3d_view, sizeof(g_3d_view));\n"
    "    if (out_projection != nullptr) std::memcpy(out_projection, g_3d_projection, sizeof(g_3d_projection));\n"
    "    if (out_view_projection != nullptr) std::memcpy(out_view_projection, g_3d_view_projection, sizeof(g_3d_view_projection));\n"
    "    return 1;\n}\n\n"
    "int MioPan_RendererGetPlanarMirrorViewProj(float y_water, int y_down_world, float out_mirror_vp[16])\n{\n"
    "    if (!g_3d_camera_valid || out_mirror_vp == nullptr) return 0;\n"
    "    MioPan_Ue5BuildMirrorViewProj(g_3d_view, g_3d_projection, y_water, y_down_world, out_mirror_vp);\n"
    "    return 1;\n}\n\n"
    "SDL_GPUTexture *MioPan_RendererGetUe5PlanarTarget(unsigned int scene_w, unsigned int scene_h)\n{\n"
    "    if (!EnsureRenderer() || scene_w == 0 || scene_h == 0) return nullptr;\n"
    "    return MioPan_Ue5GetPlanarTarget((Uint32)scene_w, (Uint32)scene_h);\n}"
)

apply("inc", '#include "miopan_rt_bvh.h"\n', '#include "miopan_rt_bvh.h"\n#include "miopan_glb_head_inject.h"\n#include "miopan_texture_override.h"\n#include "miopan_ue5_pipeline.h"\n')
apply("shut", "    ReleaseDepthProbeResources();\n    ReleaseRayTracingResources();\n    ReleaseCachedShaders();\n    ReleasePresentResources();\n}",
      "    ReleaseDepthProbeResources();\n    ReleaseRayTracingResources();\n    ReleaseCachedShaders();\n    ReleasePresentResources();\n    MioPan_Ue5Shutdown();\n    MioPan_GlbHeadShutdown();\n    MioPan_TexOverrideShutdown();\n}")
apply("init", "    std::atexit(ShutdownMeshCache);\n",
      '    MioPan_TexOverrideInit();\n    if (MioPan_GlbHeadInit(g_device, g_scene_format, g_depth_format) == 0)\n        SDL_Log("MioPan: GLB head injection init failed; continuing");\n'
      '    if (MioPan_Ue5Init(g_device, g_scene_format, g_depth_format) == 0)\n        SDL_Log("MioPan: UE5 pipeline init failed; continuing");\n    std::atexit(ShutdownMeshCache);\n')
apply("tex", "    std::vector<unsigned char> rgba = MioPan::GS::TakeDownloadedTexture();\n    TextureEntry *entry = CreatePendingTexture(\n        hash, 1 << tex0->TW, 1 << tex0->TH, std::move(rgba));", TEX_NEW)
apply("depth_sampler", DEPTH_OLD, DEPTH_NEW)
apply("ctx_fn", "void RecordFramePasses(SDL_GPUCommandBuffer *cmd,", UE5_CTX + "void RecordFramePasses(SDL_GPUCommandBuffer *cmd,")
apply("no_direct", "    bool render_direct = render_width == swapchain_width &&\n                         render_height == swapchain_height &&\n                         output_texture_format == g_scene_format;", "    bool render_direct = false;")
apply("prep", "    g_uniforms.outputSize[1] = (float)swapchain_height;\n",
      '    g_uniforms.outputSize[1] = (float)swapchain_height;\n    if (g_frame_index <= 2) SDL_Log("MioPan dbg: GlbHeadPrepareFrame");\n'
      "    if (!repeat) MioPan_GlbHeadPrepareFrame(cmd);\n    MioPan_Ue5FrameContext ue5_ctx{};\n"
      "    FillUe5FrameContext(&ue5_ctx, scene_texture, depth_ready ? g_depth_texture : nullptr, scene_texture, render_width, render_height);\n    bool ue5_sky_drawn = false;\n")
apply("sky", "            if (pass != nullptr)\n            {\n                DrawQueuedSprites(pass, cmd, render_width, render_height,",
      '            if (pass != nullptr)\n            {\n                if (!ue5_sky_drawn && !msaa_on)\n                {\n                    if (g_frame_index <= 2) SDL_Log("MioPan dbg: Ue5RenderSkyDome");\n'
      "                    MioPan_Ue5RenderSkyDome(cmd, pass, &ue5_ctx);\n                    ue5_sky_drawn = true;\n                }\n                DrawQueuedSprites(pass, cmd, render_width, render_height,")
apply("post", "    if (!repeat)\n    {\n        *capture_recorded = RecordDisplayedPage(cmd, scene_texture,",
      '    if (!render_direct)\n    {\n        if (g_frame_index <= 2) SDL_Log("MioPan dbg: Ue5RenderPostPasses");\n        MioPan_Ue5RenderPostPasses(cmd, &ue5_ctx);\n    }\n'
      '    if (g_frame_index <= 2) SDL_Log("MioPan dbg: DisplayedPage/Mirror");\n    if (!repeat)\n    {\n        *capture_recorded = RecordDisplayedPage(cmd, scene_texture,')
apply("ui_dbg", "    const bool rml_ready = MioPanRml::PrepareDrawData(g_frame_rml, cmd);",
      '    if (g_frame_index <= 2) SDL_Log("MioPan dbg: UI prepare");\n    const bool rml_ready = MioPanRml::PrepareDrawData(g_frame_rml, cmd);')
apply("bridge", "        out[i].blend = (int)draw.blend_mode;\n    }\n    return count;\n}\n}",
      "        out[i].blend = (int)draw.blend_mode;\n    }\n    return count;\n}\n" + BRIDGE + "\n}")

if crlf:
    text = text.replace("\n", "\r\n")
path.write_bytes(text.encode("utf-8"))
print(f"SELESAI: {path}")

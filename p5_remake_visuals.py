import os
from pathlib import Path

def pick(name):
    m = list(Path(".").rglob(name))
    if len(m) != 1:
        raise RuntimeError(f"Expected 1 {name}, found {m}")
    return m[0]

def patch_one(path, ops):
    raw = path.read_bytes().decode("utf-8")
    crlf = "\r\n" in raw
    text = raw.replace("\r\n", "\n")
    for tag, old, new in ops:
        n = text.count(old)
        if n != 1:
            raise RuntimeError(f"{path} [{tag}] matched {n}x (expected 1x)")
        text = text.replace(old, new, 1)
        print(f"OK {path.name} [{tag}]")
    if crlf:
        text = text.replace("\n", "\r\n")
    path.write_bytes(text.encode("utf-8"))

# 1. miopan_ue5_pipeline.h
ue5_h = pick("miopan_ue5_pipeline.h")
if "rcas_sharpen" not in ue5_h.read_text(encoding="utf-8"):
    patch_one(ue5_h, [
        ("cfg_fields",
         "    int   reversed_z;\n} MioPan_Ue5Settings;",
         "    int   reversed_z;\n"
         "    float rcas_sharpen;\n"
         "    float selective_crimson;\n"
         "    float shadow_cool_tint;\n"
         "    float depth_clarity;\n"
         "} MioPan_Ue5Settings;"),
        ("helpers_decl",
         "void MioPan_Ue5RenderPostPasses(SDL_GPUCommandBuffer *cmd,\n                                const MioPan_Ue5FrameContext *ctx);",
         "void MioPan_Ue5RenderPostPasses(SDL_GPUCommandBuffer *cmd,\n                                const MioPan_Ue5FrameContext *ctx);\n\n"
         "void  MioPan_Ue5SetWaterHeight(float y_water);\n"
         "float MioPan_Ue5GetWaterHeight(void);\n"
         "int   MioPan_Ue5WantsPlanarPass(void);\n"
         "void  MioPan_Ue5GetFogColor(float out_rgb[3]);"),
    ])

# 2. miopan_ue5_pipeline.cpp
ue5_cpp = pick("miopan_ue5_pipeline.cpp")
if "final_tex" not in ue5_cpp.read_text(encoding="utf-8"):
    NEW_DEFAULTS = (
        "void LoadDefaultSettings()\n{\n"
        "    MioPan_Ue5Settings &s = g_ue5.cfg;\n"
        "    s.enable_sky_dome = 0;\n"
        "    s.enable_puddle_ssr = 1;\n"
        "    s.enable_gtao_lite = 0;\n"
        "    s.enable_god_rays = 0;\n"
        "    s.enable_bloom = 1;\n"
        "    s.enable_katana_grade = 1;\n"
        "    s.time_sec = 0.0f;\n"
        "    s.water_height_y = 0.0f;\n"
        "    s.wetness_strength = 0.65f;\n"
        "    s.planar_weight = 1.0f;\n"
        "    s.ssr_steps = 0.0f;\n"
        "    s.fog_density = 0.0080f;\n"
        "    s.fog_height_falloff = 0.60f;\n"
        "    s.fog_max_opacity = 0.84f;\n"
        "    s.fog_color[0] = 0.025f; s.fog_color[1] = 0.032f; s.fog_color[2] = 0.044f;\n"
        "    s.moon_dir[0] = 0.35f; s.moon_dir[1] = -0.62f; s.moon_dir[2] = 0.70f;\n"
        "    s.moon_color[0] = 0.76f; s.moon_color[1] = 0.84f; s.moon_color[2] = 0.98f;\n"
        "    s.moon_intensity = 0.80f;\n"
        "    s.cloud_coverage = 0.56f;\n"
        "    s.star_intensity = 0.45f;\n"
        "    s.ao_intensity = 0.55f;\n"
        "    s.bloom_intensity = 0.32f;\n"
        "    s.bloom_threshold = 0.62f;\n"
        "    s.god_ray_intensity = 0.28f;\n"
        "    s.exposure = 1.12f;\n"
        "    s.bleach_bypass = 0.28f;\n"
        "    s.saturation = 0.90f;\n"
        "    s.contrast = 1.10f;\n"
        "    s.film_grain = 0.012f;\n"
        "    s.barrel_distortion = 0.0f;\n"
        "    s.chroma_aberration = 0.0f;\n"
        "    s.vignette = 0.36f;\n"
        "    s.ghost_proximity = 0.0f;\n"
        "    s.y_down_world = 1;\n"
        "    s.reversed_z = 1;\n"
        "    s.rcas_sharpen = 0.65f;\n"
        "    s.selective_crimson = 0.80f;\n"
        "    s.shadow_cool_tint = 0.35f;\n"
        "    s.depth_clarity = 0.24f;\n}"
    )
    raw_u = ue5_cpp.read_text(encoding="utf-8").replace("\r\n", "\n")
    i0 = raw_u.find("void LoadDefaultSettings()\n{\n    MioPan_Ue5Settings &s = g_ue5.cfg;\n    s.enable_sky_dome = 1;")
    i1 = raw_u.find("    s.y_down_world = 1;\n    s.reversed_z = 1;\n}", i0)
    if i0 < 0 or i1 < 0:
        raise RuntimeError("Could not locate LoadDefaultSettings in miopan_ue5_pipeline.cpp")
    OLD_DEFAULTS = raw_u[i0 : i1 + len("    s.y_down_world = 1;\n    s.reversed_z = 1;\n}")]
    HELPERS_CPP = (
        "void MioPan_Ue5SetWaterHeight(float y_water) { g_ue5.cfg.water_height_y = y_water; }\n"
        "float MioPan_Ue5GetWaterHeight(void) { return g_ue5.cfg.water_height_y; }\n"
        "int MioPan_Ue5WantsPlanarPass(void) { return (g_ue5.cfg.enable_puddle_ssr != 0 && g_ue5.cfg.wetness_strength > 0.001f) ? 1 : 0; }\n"
        "void MioPan_Ue5GetFogColor(float out_rgb[3])\n"
        "{\n    if (out_rgb != nullptr) { std::memcpy(out_rgb, g_ue5.cfg.fog_color, sizeof(float) * 3u); }\n}\n\n"
    )
    NEW_UI_FN = (
        "void DrawImGuiControls()\n{\n"
        "    MioPan_Ue5Settings &s = g_ue5.cfg;\n"
        '    ImGui::TextDisabled("Preset Performa (Adreno 619)");\n'
        '    if (ImGui::Button("Performa 0.5x"))\n'
        "    {\n"
        "        MioPan_RendererSetRenderResolution(MIOPAN_RENDER_RES_WINDOW_SCALE, 0.50f);\n"
        "        s.enable_sky_dome = 0; s.enable_puddle_ssr = 0; s.enable_gtao_lite = 0;\n"
        "        s.enable_god_rays = 0; s.enable_bloom = 0; s.enable_katana_grade = 1;\n"
        "        s.ssr_steps = 0.0f; s.rcas_sharpen = 0.78f; s.depth_clarity = 0.30f; s.film_grain = 0.012f;\n"
        "    }\n"
        "    ImGui::SameLine();\n"
        '    if (ImGui::Button("Seimbang 0.65x"))\n'
        "    {\n"
        "        MioPan_RendererSetRenderResolution(MIOPAN_RENDER_RES_WINDOW_SCALE, 0.65f);\n"
        "        s.enable_sky_dome = 0; s.enable_puddle_ssr = 1; s.enable_gtao_lite = 0;\n"
        "        s.enable_god_rays = 0; s.enable_bloom = 1; s.enable_katana_grade = 1;\n"
        "        s.ssr_steps = 0.0f; s.planar_weight = 1.0f; s.rcas_sharpen = 0.65f; s.depth_clarity = 0.24f; s.film_grain = 0.012f;\n"
        "    }\n"
        "    ImGui::SameLine();\n"
        '    if (ImGui::Button("Remake 1.0x"))\n'
        "    {\n"
        "        MioPan_RendererSetRenderResolution(MIOPAN_RENDER_RES_WINDOW_SCALE, 1.00f);\n"
        "        s.enable_sky_dome = 1; s.enable_puddle_ssr = 1; s.enable_gtao_lite = 1;\n"
        "        s.enable_god_rays = 0; s.enable_bloom = 1; s.enable_katana_grade = 1;\n"
        "        s.ssr_steps = 8.0f; s.planar_weight = 0.65f; s.rcas_sharpen = 0.35f; s.depth_clarity = 0.14f; s.film_grain = 0.014f;\n"
        "    }\n"
        '    ImGui::TextDisabled("Mood Warna (Linear Color Science)");\n'
        '    if (ImGui::Button("Asli Malam"))\n'
        "    {\n"
        "        s.fog_color[0] = 0.025f; s.fog_color[1] = 0.032f; s.fog_color[2] = 0.044f;\n"
        "        s.fog_density = 0.0080f; s.shadow_cool_tint = 0.35f; s.bleach_bypass = 0.28f;\n"
        "        s.selective_crimson = 0.80f; s.contrast = 1.10f; s.exposure = 1.12f; s.bloom_intensity = 0.32f;\n"
        "    }\n"
        "    ImGui::SameLine();\n"
        '    if (ImGui::Button("Hutan Bulan"))\n'
        "    {\n"
        "        s.fog_color[0] = 0.032f; s.fog_color[1] = 0.048f; s.fog_color[2] = 0.085f;\n"
        "        s.fog_density = 0.0130f; s.shadow_cool_tint = 0.65f; s.bleach_bypass = 0.34f;\n"
        "        s.selective_crimson = 0.72f; s.contrast = 1.08f; s.exposure = 1.16f; s.bloom_intensity = 0.40f;\n"
        "    }\n"
        "    ImGui::SameLine();\n"
        '    if (ImGui::Button("Lentera+Glow"))\n'
        "    {\n"
        "        s.fog_color[0] = 0.020f; s.fog_color[1] = 0.022f; s.fog_color[2] = 0.030f;\n"
        "        s.fog_density = 0.0070f; s.shadow_cool_tint = 0.24f; s.bleach_bypass = 0.22f;\n"
        "        s.selective_crimson = 0.96f; s.contrast = 1.14f; s.exposure = 1.14f; s.bloom_intensity = 0.48f;\n"
        "    }\n"
        "    int rmode = MIOPAN_RENDER_RES_WINDOW_SCALE; float rscale = 0.60f;\n"
        "    MioPan_RendererGetRenderResolution(&rmode, &rscale);\n"
        '    if (ImGui::SliderFloat("Resolusi 3D", &rscale, 0.45f, 1.00f, "%.2fx"))\n'
        "        MioPan_RendererSetRenderResolution(MIOPAN_RENDER_RES_WINDOW_SCALE, rscale);\n"
        "    int refl_mode = !s.enable_puddle_ssr ? 0 : (s.ssr_steps < 1.0f ? 1 : 2);\n"
        '    const char *refl_names[] = {"Off", "Planar Stabil (0.25x)", "Planar + SSR"};\n'
        '    if (ImGui::Combo("Pantulan Lantai", &refl_mode, refl_names, 3))\n'
        "    {\n"
        "        s.enable_puddle_ssr = refl_mode > 0 ? 1 : 0;\n"
        "        s.ssr_steps = refl_mode == 2 ? 8.0f : 0.0f;\n"
        "        s.planar_weight = refl_mode == 2 ? 0.65f : 1.0f;\n"
        "    }\n"
        '    ImGui::SliderFloat("CAS Sharpen", &s.rcas_sharpen, 0.0f, 1.0f, "%.2f");\n'
        '    ImGui::SliderFloat("Depth Clarity", &s.depth_clarity, 0.0f, 1.0f, "%.2f");\n'
        '    ImGui::SliderFloat("Crimson/Lantern Glow", &s.selective_crimson, 0.0f, 1.0f, "%.2f");\n'
        '    ImGui::SliderFloat("Cool Shadow Tint", &s.shadow_cool_tint, 0.0f, 1.0f, "%.2f");\n'
        '    ImGui::SliderFloat("Exposure", &s.exposure, 0.70f, 1.80f, "%.2f");\n'
        '    ImGui::SliderFloat("Contrast", &s.contrast, 0.80f, 1.45f, "%.2f");\n'
        '    ImGui::SliderFloat("Vignette", &s.vignette, 0.0f, 0.80f, "%.2f");\n'
        "    ImGui::Separator();"
    )
    patch_one(ue5_cpp, [
        ("inc_rend", '#include "../io/miopan_paths.h"\n',
         '#include "../io/miopan_paths.h"\n#include "miopan_renderer.h"\n'),
        ("kp_struct", "    float lens_params[4];\n};",
         "    float lens_params[4];\n    float remake_params[4];\n};"),
        ("state_tex", "    SDL_GPUTexture *godray_tex = nullptr;\n",
         "    SDL_GPUTexture *godray_tex = nullptr;\n    SDL_GPUTexture *final_tex = nullptr;\n"),
        ("defaults", OLD_DEFAULTS, NEW_DEFAULTS),
        ("rel_final", "    release(g_ue5.godray_tex);\n",
         "    release(g_ue5.godray_tex);\n    release(g_ue5.final_tex);\n"),
        ("ens_final", "    g_ue5.godray_tex = CreateRenderTarget(g_ue5.planar_w, g_ue5.planar_h, g_ue5.color_fmt);\n",
         "    g_ue5.godray_tex = CreateRenderTarget(g_ue5.planar_w, g_ue5.planar_h, g_ue5.color_fmt);\n"
         "    g_ue5.final_tex = CreateRenderTarget(g_ue5.width, g_ue5.height, g_ue5.color_fmt);\n"),
        ("gtao_stable", "        au.ao_params[3] = (float)(g_ue5.frame_index & 7u) * 0.125f;",
         "        au.ao_params[3] = 0.0f;"),
        ("kp_fill",
         "    kp.lens_params[3] = g_ue5.cfg.vignette;\n\n"
         "    const SDL_GPUTextureSamplerBinding final_binds[5] = {\n"
         "        {working_color, g_ue5.linear_clamp},\n"
         "        {bloom_srv, g_ue5.linear_clamp},\n"
         "        {ao_srv, g_ue5.linear_clamp},\n"
         "        {ray_srv, g_ue5.linear_clamp},\n"
         "        {ctx->scene_depth, g_ue5.nearest_clamp},\n"
         "    };\n"
         "    RunFullscreenPass(cmd, ctx->final_output, g_ue5.pipe_katana,\n"
         "                      final_binds, 5, &kp, sizeof(kp));",
         "    kp.lens_params[3] = g_ue5.cfg.vignette;\n"
         "    kp.remake_params[0] = g_ue5.cfg.rcas_sharpen;\n"
         "    kp.remake_params[1] = g_ue5.cfg.selective_crimson;\n"
         "    kp.remake_params[2] = g_ue5.cfg.shadow_cool_tint;\n"
         "    kp.remake_params[3] = g_ue5.cfg.depth_clarity;\n\n"
         "    const SDL_GPUTextureSamplerBinding final_binds[5] = {\n"
         "        {working_color, g_ue5.linear_clamp},\n"
         "        {bloom_srv, g_ue5.linear_clamp},\n"
         "        {ao_srv, g_ue5.linear_clamp},\n"
         "        {ray_srv, g_ue5.linear_clamp},\n"
         "        {ctx->scene_depth, g_ue5.nearest_clamp},\n"
         "    };\n"
         "    SDL_GPUTexture *target_out = (working_color == ctx->final_output && g_ue5.final_tex != nullptr)\n"
         "                                     ? g_ue5.final_tex\n"
         "                                     : ctx->final_output;\n"
         "    RunFullscreenPass(cmd, target_out, g_ue5.pipe_katana,\n"
         "                      final_binds, 5, &kp, sizeof(kp));\n"
         "    if (target_out != ctx->final_output)\n"
         "    {\n"
         "        SDL_GPUBlitInfo copy_back{};\n"
         "        copy_back.source.texture = target_out;\n"
         "        copy_back.source.w = ctx->width;\n"
         "        copy_back.source.h = ctx->height;\n"
         "        copy_back.destination.texture = ctx->final_output;\n"
         "        copy_back.destination.w = ctx->width;\n"
         "        copy_back.destination.h = ctx->height;\n"
         "        copy_back.load_op = SDL_GPU_LOADOP_DONT_CARE;\n"
         "        copy_back.filter = SDL_GPU_FILTER_NEAREST;\n"
         "        SDL_BlitGPUTexture(cmd, &copy_back);\n"
         "    }"),
        ("helpers_def", "SDL_GPUTexture *MioPan_Ue5GetPlanarTarget(Uint32 scene_w, Uint32 scene_h)",
         HELPERS_CPP + "SDL_GPUTexture *MioPan_Ue5GetPlanarTarget(Uint32 scene_w, Uint32 scene_h)"),
        ("ui_controls", "void DrawImGuiControls()\n{\n    MioPan_Ue5Settings &s = g_ue5.cfg;", NEW_UI_FN),
    ])

# 3. miopan_renderer.cpp
rend = pick("miopan_renderer.cpp")
if "RecordPlanarReflectionPass" not in rend.read_text(encoding="utf-8"):
    touch_called_elsewhere = False
    for f in Path(".").rglob("*"):
        if f.suffix in (".c", ".cpp", ".cc") and f.name != "miopan_touch_controls.cpp":
            try:
                if "MioPan_TouchProcessEvent(" in f.read_text(encoding="utf-8", errors="ignore"):
                    touch_called_elsewhere = True
                    break
            except Exception:
                pass
    PLANAR_CODE = (
        "SDL_GPUTexture *g_planar_depth_texture = nullptr;\n"
        "Uint32 g_planar_depth_w = 0;\nUint32 g_planar_depth_h = 0;\n"
        "SDL_GPUGraphicsPipeline *g_planar_pipelines[kPipelineLayoutCount] = {};\n"
        "bool g_planar_failed = false;\n"
        "void ReleasePlanarResources()\n{\n"
        "    if (g_device != nullptr)\n    {\n"
        "        if (g_planar_depth_texture != nullptr) SDL_ReleaseGPUTexture(g_device, g_planar_depth_texture);\n"
        "        for (int i = 0; i < kPipelineLayoutCount; ++i)\n"
        "            if (g_planar_pipelines[i] != nullptr) SDL_ReleaseGPUGraphicsPipeline(g_device, g_planar_pipelines[i]);\n"
        "    }\n"
        "    g_planar_depth_texture = nullptr; g_planar_depth_w = 0; g_planar_depth_h = 0;\n"
        "    std::memset(g_planar_pipelines, 0, sizeof(g_planar_pipelines));\n    g_planar_failed = false;\n}\n"
        "bool EnsurePlanarResources(Uint32 pw, Uint32 ph)\n{\n"
        "    if (g_planar_failed || pw == 0 || ph == 0) return false;\n"
        "    if (g_planar_depth_texture == nullptr || g_planar_depth_w != pw || g_planar_depth_h != ph)\n    {\n"
        "        if (g_planar_depth_texture != nullptr) SDL_ReleaseGPUTexture(g_device, g_planar_depth_texture);\n"
        "        SDL_GPUTextureCreateInfo dinfo{};\n"
        "        dinfo.type = SDL_GPU_TEXTURETYPE_2D; dinfo.format = g_depth_format;\n"
        "        dinfo.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;\n"
        "        dinfo.width = pw; dinfo.height = ph; dinfo.layer_count_or_depth = 1; dinfo.num_levels = 1;\n"
        "        dinfo.sample_count = SDL_GPU_SAMPLECOUNT_1;\n"
        "        g_planar_depth_texture = SDL_CreateGPUTexture(g_device, &dinfo);\n"
        "        if (g_planar_depth_texture == nullptr) { g_planar_failed = true; return false; }\n"
        "        g_planar_depth_w = pw; g_planar_depth_h = ph;\n    }\n"
        "    for (int i = 0; i < kPipelineLayoutCount; ++i)\n    {\n"
        "        if (g_planar_pipelines[i] != nullptr) continue;\n"
        "        const MeshPipelineLayout layout = (MeshPipelineLayout)i;\n"
        '        const char *vs_name = layout == MESH_PIPELINE_CACHED_ANIMATED ? "mesh_animated_lit.vert" : "mesh.vert";\n'
        "        SDL_GPUShader *vs = GetCachedShader(vs_name, SDL_GPU_SHADERSTAGE_VERTEX, 0);\n"
        '        SDL_GPUShader *ps = GetCachedShader("sprite.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 2);\n'
        "        if (vs == nullptr || ps == nullptr) { g_planar_failed = true; return false; }\n"
        "        SDL_GPUVertexBufferDescription bdesc[2]{}; SDL_GPUVertexAttribute attrs[4]{};\n"
        "        Uint32 nbuf = 0, nattr = 0;\n"
        "        BuildMeshVertexInput(layout, false, bdesc, attrs, &nbuf, &nattr);\n"
        "        SDL_GPUColorTargetDescription cdesc{}; cdesc.format = g_scene_format;\n"
        "        cdesc.blend_state = BlendStateForMode(GS_BLEND_ALPHA);\n"
        "        SDL_GPUGraphicsPipelineCreateInfo info{};\n"
        "        info.vertex_shader = vs; info.fragment_shader = ps;\n"
        "        info.vertex_input_state.vertex_buffer_descriptions = bdesc;\n"
        "        info.vertex_input_state.num_vertex_buffers = nbuf;\n"
        "        info.vertex_input_state.vertex_attributes = attrs;\n"
        "        info.vertex_input_state.num_vertex_attributes = nattr;\n"
        "        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;\n"
        "        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;\n"
        "        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;\n"
        "        info.rasterizer_state.enable_depth_clip = true;\n"
        "        info.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;\n"
        "        info.depth_stencil_state.enable_depth_test = true;\n"
        "        info.depth_stencil_state.enable_depth_write = true;\n"
        "        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;\n"
        "        info.target_info.color_target_descriptions = &cdesc;\n"
        "        info.target_info.num_color_targets = 1;\n"
        "        info.target_info.has_depth_stencil_target = true;\n"
        "        info.target_info.depth_stencil_format = g_depth_format;\n"
        "        g_planar_pipelines[i] = SDL_CreateGPUGraphicsPipeline(g_device, &info);\n"
        "        if (g_planar_pipelines[i] == nullptr) { g_planar_failed = true; return false; }\n    }\n"
        "    return true;\n}\n"
        "void RecordPlanarReflectionPass(SDL_GPUCommandBuffer *cmd, Uint32 scene_w, Uint32 scene_h,\n"
        "                                bool streamed_ready, bool colours_ready, bool animated_ready)\n{\n"
        "    if (MioPan_Ue5WantsPlanarPass() == 0 || !g_3d_camera_valid) return;\n"
        "    SDL_GPUTexture *planar_tex = MioPan_Ue5GetPlanarTarget(scene_w, scene_h);\n"
        "    const Uint32 pw = std::max<Uint32>(1, scene_w / 2);\n"
        "    const Uint32 ph = std::max<Uint32>(1, scene_h / 2);\n"
        "    if (planar_tex == nullptr || !EnsurePlanarResources(pw, ph)) return;\n"
        "    float fog_rgb[3] = {0.025f, 0.032f, 0.044f};\n    MioPan_Ue5GetFogColor(fog_rgb);\n"
        "    SDL_GPUColorTargetInfo cinfo{}; cinfo.texture = planar_tex;\n"
        "    cinfo.clear_color = {fog_rgb[0], fog_rgb[1], fog_rgb[2], 1.0f};\n"
        "    cinfo.load_op = SDL_GPU_LOADOP_CLEAR; cinfo.store_op = SDL_GPU_STOREOP_STORE;\n"
        "    SDL_GPUDepthStencilTargetInfo dinfo{}; dinfo.texture = g_planar_depth_texture; dinfo.clear_depth = 0.0f;\n"
        "    dinfo.load_op = SDL_GPU_LOADOP_CLEAR; dinfo.store_op = SDL_GPU_STOREOP_DONT_CARE;\n"
        "    dinfo.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE; dinfo.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;\n"
        "    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &cinfo, 1, &dinfo);\n"
        "    if (pass == nullptr) return;\n"
        "    const SDL_GPUViewport vp = BuildOutputViewport(pw, ph);\n    SDL_SetGPUViewport(pass, &vp);\n"
        "    const float y_water = MioPan_Ue5GetWaterHeight();\n"
        "    float refl[16], mirror_view[16], mirror_vp[16];\n"
        "    SetIdentityMatrix(refl); refl[5] = -1.0f; refl[13] = 2.0f * y_water;\n"
        "    MulMatrixRowMajor(mirror_view, refl, g_3d_view);\n    MulMatrixRowMajor(mirror_vp, mirror_view, g_3d_projection);\n"
        "    const SpriteUniformBlock saved_u = g_uniforms;\n"
        "    SDL_GPUGraphicsPipeline *bound = nullptr;\n"
        "    Uint32 bound_vl = std::numeric_limits<Uint32>::max();\n    bool streamed_bound = false;\n"
        "    for (const DrawCommand &draw : g_draws)\n    {\n"
        "        if (!draw.transform_mesh || draw.shadow_caster || draw.shadow_receiver || draw.finder_mask) continue;\n"
        "        if (draw.blend_mode == GS_BLEND_SUB) continue;\n"
        "        if (!DrawGeometryReady(draw, streamed_ready, colours_ready, animated_ready)) continue;\n"
        "        const MeshPipelineLayout layout = DrawPipelineLayout(draw);\n"
        "        SDL_GPUGraphicsPipeline *pipe = g_planar_pipelines[layout];\n"
        "        if (pipe == nullptr) continue;\n"
        "        if (pipe != bound) { SDL_BindGPUGraphicsPipeline(pass, pipe); bound = pipe; streamed_bound = false; }\n"
        "        MulMatrixRowMajor(g_uniforms.mvp, draw.model, mirror_vp);\n"
        "        std::memcpy(g_uniforms.model, draw.model, sizeof(g_uniforms.model));\n"
        "        std::memcpy(g_uniforms.alphaTest, draw.alpha_test, sizeof(g_uniforms.alphaTest));\n"
        "        g_uniforms.fogColor[3] = 0.0f;\n"
        "        SDL_PushGPUVertexUniformData(cmd, 0, &g_uniforms, (Uint32)sizeof(g_uniforms));\n"
        "        SDL_PushGPUFragmentUniformData(cmd, 0, &g_uniforms, (Uint32)sizeof(g_uniforms));\n"
        "        if (draw.animated_mesh)\n        {\n"
        "            if (draw.vertex_light_index >= g_vertex_light_states.size()) continue;\n"
        "            if (draw.vertex_light_index != bound_vl)\n            {\n"
        "                SDL_PushGPUVertexUniformData(cmd, 1, &g_vertex_light_states[draw.vertex_light_index], (Uint32)sizeof(MioPanLightState));\n"
        "                bound_vl = draw.vertex_light_index;\n            }\n        }\n"
        "        SDL_GPUTextureSamplerBinding samps[2]{};\n"
        "        samps[0].texture = draw.texture; samps[0].sampler = g_samplers[0][draw.repeat_uv ? 1 : 0][1][1];\n"
        "        samps[1].texture = g_white_texture; samps[1].sampler = g_samplers[0][0][1][1];\n"
        "        SDL_BindGPUFragmentSamplers(pass, 0, samps, 2);\n"
        "        if (draw.resident_mesh) { DrawResidentMesh(pass, draw); streamed_bound = false; }\n"
        "        else if (draw.indexed_mesh)\n        {\n"
        "            if (draw.cached_mesh == nullptr || draw.cached_mesh->vertex_buffer == nullptr || draw.cached_mesh->index_buffer == nullptr) continue;\n"
        "            SDL_GPUBufferBinding vb[2]{};\n"
        "            vb[0].buffer = draw.cached_mesh->vertex_buffer; vb[0].offset = draw.cached_mesh->vertex_buffer_offset;\n"
        "            if (draw.animated_mesh) { if (g_animated_mesh_buffer == nullptr) continue; vb[1].buffer = g_animated_mesh_buffer; vb[1].offset = draw.first_animated_mesh_vertex * (Uint32)sizeof(AnimatedMeshVertex); }\n"
        "            else { if (g_mesh_colour_buffer == nullptr) continue; vb[1].buffer = g_mesh_colour_buffer; vb[1].offset = draw.first_mesh_colour * (Uint32)sizeof(MeshColour); }\n"
        "            SDL_BindGPUVertexBuffers(pass, 0, vb, 2);\n"
        "            SDL_GPUBufferBinding ib{}; ib.buffer = draw.cached_mesh->index_buffer; ib.offset = draw.cached_mesh->index_buffer_offset;\n"
        "            SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);\n"
        "            SDL_DrawGPUIndexedPrimitives(pass, draw.cached_mesh->index_count, 1, 0, 0, 0);\n            streamed_bound = false;\n        }\n"
        "        else\n        {\n"
        "            if (g_vertex_buffer == nullptr) continue;\n"
        "            if (!streamed_bound) { SDL_GPUBufferBinding vb{}; vb.buffer = g_vertex_buffer; SDL_BindGPUVertexBuffers(pass, 0, &vb, 1); streamed_bound = true; }\n"
        "            DrawStreamedPrimitives(pass, draw);\n        }\n    }\n"
        "    g_uniforms = saved_u;\n    SDL_EndGPURenderPass(pass);\n}\n\n"
    )
    ops = [
        ("inc_touch", '#include "miopan_ue5_pipeline.h"\n',
         '#include "miopan_ue5_pipeline.h"\n#include "../io/miopan_touch_controls.h"\n'
         'extern "C" int MioPan_InputTouchPointBusy(float x, float y);\n'),
        ("default_spot_lit", "int g_lighting_mode = MIOPAN_LIGHTING_VERTEX;",
         "#ifdef __ANDROID__\nint g_lighting_mode = MIOPAN_LIGHTING_FRAGMENT;\n#else\nint g_lighting_mode = MIOPAN_LIGHTING_VERTEX;\n#endif"),
        ("android_fs_res",
         '    g_window = SDL_CreateWindow(\n        "MioPan", g_windowed_width, g_windowed_height,\n        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);',
         '#ifdef __ANDROID__\n    g_window_mode = MIOPAN_WINDOW_MODE_BORDERLESS;\n'
         '    if (g_render_res_mode == MIOPAN_RENDER_RES_MATCH_WINDOW)\n    {\n'
         '        g_render_res_mode = MIOPAN_RENDER_RES_WINDOW_SCALE;\n        g_render_res_scale = 0.60f;\n    }\n#endif\n'
         '    g_window = SDL_CreateWindow(\n        "MioPan", g_windowed_width, g_windowed_height,\n        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);'),
        ("planar_fwd", "void ReleasePresentResources();\n",
         "void ReleasePresentResources();\nvoid ReleasePlanarResources();\n"),
        ("planar_def", "void FillUe5FrameContext(", PLANAR_CODE + "void FillUe5FrameContext("),
        ("planar_rel", "    MioPan_Ue5Shutdown();\n", "    ReleasePlanarResources();\n    MioPan_Ue5Shutdown();\n"),
        ("planar_call",
         "    RecordShadowMaskPass(cmd, render_width, render_height, vertices_uploaded,\n                         colours_ready, animated_vertices_ready);",
         "    RecordShadowMaskPass(cmd, render_width, render_height, vertices_uploaded,\n                         colours_ready, animated_vertices_ready);\n"
         "    RecordPlanarReflectionPass(cmd, render_width, render_height, vertices_uploaded,\n                               colours_ready, animated_vertices_ready);"),
    ]
    if not touch_called_elsewhere:
        ops.append((
            "wire_touch_look", "    MioPan_InputProcessEvent(&event);\n",
            "#ifdef __ANDROID__\n    if (event.type == SDL_EVENT_FINGER_DOWN)\n    {\n"
            "        if (!MioPan_InputTouchPointBusy(event.tfinger.x, event.tfinger.y))\n"
            "            MioPan_TouchProcessEvent(&event);\n    }\n"
            "    else if (event.type == SDL_EVENT_FINGER_MOTION || event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED)\n"
            "    {\n        MioPan_TouchProcessEvent(&event);\n    }\n"
            "    else if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WILL_ENTER_BACKGROUND)\n"
            "    {\n        MioPan_TouchReset();\n    }\n#endif\n    MioPan_InputProcessEvent(&event);\n",
        ))
    patch_one(rend, ops)

# 4. miopan_remake_camera.h & .cpp (add SyncPose + floor guard + anti-front + ray throttle)
cam_h = pick("miopan_remake_camera.h")
if "MioPan_RemakeCamSyncPose" not in cam_h.read_text(encoding="utf-8"):
    patch_one(cam_h, [
        ("rc_h_sync",
         "void  MioPan_RemakeCamNotifyShutter(void);",
         "void  MioPan_RemakeCamNotifyShutter(void);\nvoid  MioPan_RemakeCamSyncPose(float yaw_rad, float pitch_rad);"),
    ])

cam_cpp = pick("miopan_remake_camera.cpp")
if "MioPan_RemakeCamSyncPose" not in cam_cpp.read_text(encoding="utf-8"):
    patch_one(cam_cpp, [
        ("rc_cpp_sync",
         "void MioPan_RemakeCamNotifyShutter(void)    { if (g_cam.initialized) { g_cam.pending_shutter = 1; } }",
         "void MioPan_RemakeCamNotifyShutter(void)    { if (g_cam.initialized) { g_cam.pending_shutter = 1; } }\n"
         "void MioPan_RemakeCamSyncPose(float yaw_rad, float pitch_rad)\n{\n"
         "    if (!g_cam.initialized) { MioPan_RemakeCamInit(); }\n"
         "    g_cam.cmd_yaw = WrapAngle(yaw_rad);\n"
         "    g_cam.cmd_pitch = Clamp(pitch_rad, kPitchMinRad, kPitchMaxRad);\n"
         "    MioPan_Spring1DReset(&g_cam.yaw_spring, g_cam.cmd_yaw);\n"
         "    MioPan_Spring1DReset(&g_cam.pitch_spring, g_cam.cmd_pitch);\n}"),
    ])

if "first_or_resumed" not in cam_cpp.read_text(encoding="utf-8"):
    patch_one(cam_cpp, [
        ("rc_state_fields",
         "    int   initialized;\n\n    ClassicScareRule scare_rules[kMaxClassicScares];",
         "    float smooth_speed_mps;\n"
         "    float impulse_cd;\n"
         "    float cached_hit_pref;\n"
         "    float cached_hit_opp;\n"
         "    int   cached_ghost_los;\n"
         "    int   ray_frame_cnt;\n"
         "    int   initialized;\n\n    ClassicScareRule scare_rules[kMaxClassicScares];"),
        ("rc_def_preserve",  "    c.preserve_special_cam  = 1;",    "    c.preserve_special_cam  = 0;"),
        ("rc_def_sh_x",      "    c.shoulder_offset_x     = 0.36f;", "    c.shoulder_offset_x     = 0.38f;"),
        ("rc_def_piv_y",     "    c.pivot_height_y        = 1.30f;", "    c.pivot_height_y        = 1.40f;"),
        ("rc_def_boom",      "    c.base_boom_dist        = 1.52f;", "    c.base_boom_dist        = 1.56f;"),
        ("rc_def_idle",      "    c.idle_boom_dist        = 1.40f;", "    c.idle_boom_dist        = 1.42f;"),
        ("rc_def_sprint",    "    c.sprint_boom_dist      = 1.90f;", "    c.sprint_boom_dist      = 1.92f;"),
        ("rc_def_pitch",     "    c.rest_pitch_deg        = -4.5f;", "    c.rest_pitch_deg        = -7.5f;"),
        ("rc_def_follow",    "    c.auto_follow_strength  = 1.0f;",  "    c.auto_follow_strength  = 0.55f;"),
        ("rc_def_brake",     "    c.brake_bounce_strength = 1.0f;",  "    c.brake_bounce_strength = 0.40f;"),
        ("rc_def_roll",      "    c.roll_max_deg          = 1.45f;", "    c.roll_max_deg          = 0.50f;"),
        ("rc_reset_cache",
         "    g_cam.classic_t = 0.0f;\n}",
         "    g_cam.classic_t = 0.0f;\n"
         "    g_cam.smooth_speed_mps = 0.0f;\n"
         "    g_cam.impulse_cd = 0.0f;\n"
         "    g_cam.cached_hit_pref = 1.0f;\n"
         "    g_cam.cached_hit_opp = 1.0f;\n"
         "    g_cam.cached_ghost_los = 1;\n"
         "    g_cam.ray_frame_cnt = 0;\n}"),
        ("rc_softer_impulse",
         "    MioPan_Spring1DImpulse(&g_cam.brake_boom_spring, -2.85f * e);\n"
         "    MioPan_Spring1DImpulse(&g_cam.brake_pitch_spring, -(nod_deg * 21.0f * kDegToRad) * e);\n"
         "    MioPan_Spring1DImpulse(&g_cam.vert_drop_spring, -0.45f * e);\n"
         "    MioPan_Spring1DImpulse(&g_cam.fov_pulse_spring, -24.0f * e);",
         "    MioPan_Spring1DImpulse(&g_cam.brake_boom_spring, -1.20f * e);\n"
         "    MioPan_Spring1DImpulse(&g_cam.brake_pitch_spring, -(nod_deg * 10.0f * kDegToRad) * e);\n"
         "    MioPan_Spring1DImpulse(&g_cam.vert_drop_spring, -0.15f * e);\n"
         "    MioPan_Spring1DImpulse(&g_cam.fov_pulse_spring, -8.0f * e);"),
        ("rc_first_or_resumed",
         "    const bool teleported = (g_cam.has_prev_sample == 0) || (Len3(jump_vec) > kTeleportSnapM);\n"
         "    if (teleported)\n"
         "    {\n"
         "        const float keep_yaw = (g_cam.has_prev_sample == 0) ? in->player_yaw_rad : g_cam.cmd_yaw;\n"
         "        ResetAllSprings(keep_yaw, in->player_pos);\n"
         "    }",
         "    const bool first_or_resumed = (g_cam.has_prev_sample == 0) || (g_cam.view_active == 0);\n"
         "    const bool teleported = first_or_resumed || (Len3(jump_vec) > kTeleportSnapM);\n"
         "    if (teleported)\n"
         "    {\n"
         "        const float keep_yaw = first_or_resumed ? in->player_yaw_rad : g_cam.cmd_yaw;\n"
         "        ResetAllSprings(keep_yaw, in->player_pos);\n"
         "    }"),
        ("rc_smooth_speed",
         "    const float actual_speed_mps = (!teleported && dt > 1e-5f)\n"
         "                                       ? (actual_vel_xz_m / safe_dt)\n"
         "                                       : std::max(in->player_speed_mps, 0.0f);",
         "    const bool is_real_frame = (in->is_forecasting == 0);\n"
         "    if (is_real_frame) { g_cam.ray_frame_cnt++; }\n"
         "    g_cam.impulse_cd = std::max(0.0f, g_cam.impulse_cd - dt);\n"
         "    const float raw_speed_mps = (!teleported && dt > 1e-5f)\n"
         "                                    ? std::min(actual_vel_xz_m / safe_dt, 6.0f)\n"
         "                                    : std::max(in->player_speed_mps, 0.0f);\n"
         "    const float spd_a = 1.0f - std::exp(((actual_vel_xz_m > 1e-4f) ? -14.0f : -7.5f) * dt);\n"
         "    g_cam.smooth_speed_mps = Lerp(g_cam.smooth_speed_mps, raw_speed_mps, spd_a);\n"
         "    const float actual_speed_mps = g_cam.smooth_speed_mps;"),
        ("rc_pitch_clamp_exp",
         "    if (has_manual_look)\n    {\n        g_cam.cmd_yaw = WrapAngle(g_cam.cmd_yaw + total_dyaw);\n"
         "        g_cam.cmd_pitch = Clamp(g_cam.cmd_pitch + total_dpitch, kPitchMinRad, kPitchMaxRad);\n"
         "        g_cam.manual_grace_timer = (in->is_manual_touch_or_mouse != 0 && has_direct_look)\n"
         "                                       ? kManualGraceMouseSec\n"
         "                                       : kManualGraceTouchSec;\n"
         "        g_cam.move_no_look_timer = 0.0f;\n"
         "        g_cam.recentre_active = 0;\n"
         "        g_cam.quick_turn_active = 0;\n"
         "    }\n    else\n    {\n"
         "        g_cam.manual_grace_timer = std::max(0.0f, g_cam.manual_grace_timer - dt);\n    }",
         "    const float exp_pmin = (in->is_obscura_mode != 0) ? kPitchMinRad : (-26.0f * kDegToRad);\n"
         "    const float exp_pmax = (in->is_obscura_mode != 0) ? kPitchMaxRad : ( 16.0f * kDegToRad);\n"
         "    if (has_manual_look)\n    {\n        g_cam.cmd_yaw = WrapAngle(g_cam.cmd_yaw + total_dyaw);\n"
         "        g_cam.cmd_pitch = Clamp(g_cam.cmd_pitch + total_dpitch, exp_pmin, exp_pmax);\n"
         "        g_cam.manual_grace_timer = (in->is_manual_touch_or_mouse != 0 && has_direct_look)\n"
         "                                       ? kManualGraceMouseSec\n"
         "                                       : kManualGraceTouchSec;\n"
         "        g_cam.move_no_look_timer = 0.0f;\n"
         "        g_cam.recentre_active = 0;\n"
         "        g_cam.quick_turn_active = 0;\n"
         "    }\n    else\n    {\n"
         "        g_cam.manual_grace_timer = std::max(0.0f, g_cam.manual_grace_timer - dt);\n"
         "        g_cam.cmd_pitch = Clamp(g_cam.cmd_pitch, exp_pmin, exp_pmax);\n    }"),
        ("rc_throttle_ghost_los",
         "                if (use_cast)\n"
         "                {\n"
         "                    float g_origin[3] = {\n"
         "                        in->player_pos[0],\n"
         "                        in->player_pos[1] + up_sign * (c.pivot_height_y * scale),\n"
         "                        in->player_pos[2],\n"
         "                    };\n"
         "                    const float hit_m = CastRayMetres(g_origin, to_g, gdist, 0.04f, true);\n"
         "                    los_ok = (hit_m >= gdist - 0.35f);\n"
         "                }",
         "                if (use_cast)\n"
         "                {\n"
         "                    if (is_real_frame && ((g_cam.ray_frame_cnt & 3) == 0 || teleported))\n"
         "                    {\n"
         "                        float g_origin[3] = {\n"
         "                            in->player_pos[0],\n"
         "                            in->player_pos[1] + up_sign * (c.pivot_height_y * scale),\n"
         "                            in->player_pos[2],\n"
         "                        };\n"
         "                        const float hit_m = CastRayMetres(g_origin, to_g, gdist, 0.04f, true);\n"
         "                        g_cam.cached_ghost_los = (hit_m >= gdist - 0.35f) ? 1 : 0;\n"
         "                    }\n"
         "                    los_ok = (g_cam.cached_ghost_los != 0);\n"
         "                }"),
        ("rc_calm_orbit",
         "                if (abs_turn_deg >= 20.0f && abs_turn_deg <= 125.0f)\n"
         "                {\n                    g_cam.move_same_dir_timer = 0.0f;\n"
         "                    allow_orbit = true;\n                    follow_rate = 1.65f;\n                }\n"
         "                else if (abs_turn_deg > 125.0f)\n"
         "                {\n                    g_cam.move_same_dir_timer += dt;\n"
         "                    if (g_cam.move_same_dir_timer > 0.55f)\n                    {\n"
         "                        allow_orbit = true;\n                        follow_rate = 1.15f;\n                    }\n                }",
         "                const bool orbit_env_ok = (in->is_stairs_up == 0 && in->is_stairs_down == 0 && g_cam.collision_dist_m > 0.95f);\n"
         "                if (orbit_env_ok && abs_turn_deg >= 35.0f && abs_turn_deg <= 115.0f)\n"
         "                {\n                    g_cam.move_same_dir_timer = 0.0f;\n"
         "                    allow_orbit = true;\n                    follow_rate = 0.70f;\n                }\n"
         "                else if (orbit_env_ok && abs_turn_deg > 115.0f)\n"
         "                {\n                    g_cam.move_same_dir_timer += dt;\n"
         "                    if (g_cam.move_same_dir_timer > 1.35f)\n                    {\n"
         "                        allow_orbit = true;\n                        follow_rate = 0.50f;\n                    }\n                }"),
        ("rc_orbit_cast_guard",
         "                    const float clear_m = CastRayMetres(probe_o, side_dir, 0.90f, 0.08f, use_cast);",
         "                    const float clear_m = (use_cast && is_real_frame) ? CastRayMetres(probe_o, side_dir, 0.90f, 0.08f, true) : 0.90f;"),
        ("rc_stair_gentle",
         "    if (in->is_stairs_up != 0)        { stair_pitch_target =  3.5f * kDegToRad; }\n"
         "    else if (in->is_stairs_down != 0) { stair_pitch_target = -5.5f * kDegToRad; }",
         "    if (in->is_stairs_up != 0)        { stair_pitch_target =  2.0f * kDegToRad; }\n"
         "    else if (in->is_stairs_down != 0) { stair_pitch_target = -4.0f * kDegToRad; }"),
        ("rc_brake_cooldown",
         "    if (!teleported && (stopped_from_sprint || sharp_decel) && in->is_obscura_mode == 0)",
         "    if (!teleported && is_real_frame && g_cam.impulse_cd <= 0.0f && g_cam.collision_dist_m > 0.85f && (stopped_from_sprint || sharp_decel) && in->is_obscura_mode == 0)"),
        ("rc_brake_cd_set",
         "        TriggerBrakeImpulse(e, c.brake_bounce_strength, c.brake_nod_deg);\n        if (stopped_from_sprint) { g_cam.peak_sprint_speed_mps = 0.0f; }",
         "        TriggerBrakeImpulse(e, c.brake_bounce_strength, c.brake_nod_deg);\n        g_cam.impulse_cd = 0.38f;\n        if (stopped_from_sprint) { g_cam.peak_sprint_speed_mps = 0.0f; }"),
        ("rc_launch_cd",
         "    if (!teleported && g_cam.prev_sprinting == 0 && is_sprinting && in->is_obscura_mode == 0)",
         "    if (!teleported && is_real_frame && g_cam.impulse_cd <= 0.0f && g_cam.collision_dist_m > 0.85f && g_cam.prev_sprinting == 0 && is_sprinting && in->is_obscura_mode == 0)"),
        ("rc_launch_soft",
         "        MioPan_Spring1DImpulse(&g_cam.brake_boom_spring, 1.35f * c.brake_bounce_strength);",
         "        MioPan_Spring1DImpulse(&g_cam.brake_boom_spring, 0.80f * c.brake_bounce_strength);\n        g_cam.impulse_cd = 0.32f;"),
        ("rc_throttle_whisker",
         "    const float hit_pref = CastRayMetres(base_pivot,\n"
         "                                         (preferred_sign > 0.0f) ? cam_right_xz : cam_neg_right,\n"
         "                                         probe_m, 0.08f, use_cast);\n"
         "    const float hit_opp  = CastRayMetres(base_pivot,\n"
         "                                         (preferred_sign > 0.0f) ? cam_neg_right : cam_right_xz,\n"
         "                                         probe_m, 0.08f, use_cast);",
         "    if (use_cast && is_real_frame && ((g_cam.ray_frame_cnt % 3) == 0 || teleported))\n"
         "    {\n"
         "        g_cam.cached_hit_pref = CastRayMetres(base_pivot, (preferred_sign > 0.0f) ? cam_right_xz : cam_neg_right, probe_m, 0.08f, true);\n"
         "        g_cam.cached_hit_opp  = CastRayMetres(base_pivot, (preferred_sign > 0.0f) ? cam_neg_right : cam_right_xz, probe_m, 0.08f, true);\n"
         "    }\n"
         "    const float hit_pref = use_cast ? g_cam.cached_hit_pref : probe_m;\n"
         "    const float hit_opp  = use_cast ? g_cam.cached_hit_opp  : probe_m;"),
        ("rc_kill_bad_ceiling_tuck",
         "    const float up_clear_m = CastRayMetres(base_pivot, world_up, 0.45f, 0.06f, use_cast);\n"
         "    const float target_tuck_m = (up_clear_m < 0.30f) ? (0.30f - up_clear_m) : 0.0f;\n"
         "    g_cam.ceiling_tuck_m = Lerp(g_cam.ceiling_tuck_m, target_tuck_m, Clamp(14.0f * dt, 0.0f, 1.0f));",
         "    g_cam.ceiling_tuck_m = 0.0f;"),
        ("rc_final_pitch_clamp",
         "    const float final_pitch = Clamp(pitch_smoothed + stair_pitch + brake_pitch * (1.0f - obscura_blend),\n"
         "                                    kPitchMinRad, kPitchMaxRad);",
         "    const float final_pitch = Clamp(pitch_smoothed + stair_pitch + brake_pitch * (1.0f - obscura_blend),\n"
         "                                    exp_pmin, exp_pmax);"),
        ("rc_boom_safe",
         "    const float want_boom_m = Clamp(base_boom_m + brake_boom_m, 0.35f, 3.00f);\n"
         "    const float cast_raw = CastRayMetres(shoulder_pivot,\n"
         "                                         back_dir,\n"
         "                                         want_boom_m + c.wall_margin_m,\n"
         "                                         c.collision_radius_m,\n"
         "                                         use_cast);\n"
         "    const float room_m = std::max(cast_raw - c.wall_margin_m, 0.0f);",
         "    const float want_boom_m = Clamp(base_boom_m + brake_boom_m, 0.62f, 3.00f);\n"
         "    const float cast_raw = (use_cast && is_real_frame)\n"
         "                               ? CastRayMetres(shoulder_pivot, back_dir, want_boom_m + c.wall_margin_m, c.collision_radius_m, true)\n"
         "                               : (g_cam.collision_dist_m + c.wall_margin_m);\n"
         "    const float room_m = std::max(cast_raw - c.wall_margin_m, 0.28f);"),
        ("rc_hard_floor_guard",
         "    float rm_eye[3] = {\n"
         "        shoulder_pivot[0] + back_dir[0] * (final_boom_m * scale) + cam_right_xz[0] * micro_x,\n"
         "        shoulder_pivot[1] + back_dir[1] * (final_boom_m * scale) + micro_y,\n"
         "        shoulder_pivot[2] + back_dir[2] * (final_boom_m * scale) + cam_right_xz[2] * micro_x,\n"
         "    };",
         "    float rm_eye[3] = {\n"
         "        shoulder_pivot[0] + back_dir[0] * (final_boom_m * scale) + cam_right_xz[0] * micro_x,\n"
         "        shoulder_pivot[1] + back_dir[1] * (final_boom_m * scale) + micro_y,\n"
         "        shoulder_pivot[2] + back_dir[2] * (final_boom_m * scale) + cam_right_xz[2] * micro_x,\n"
         "    };\n"
         "    if (obscura_blend < 0.5f)\n"
         "    {\n"
         "        const float min_eye_h_m = 1.22f;\n"
         "        const float max_eye_h_m = 2.15f;\n"
         "        if (c.y_down_world != 0)\n"
         "        {\n"
         "            rm_eye[1] = Clamp(rm_eye[1], in->player_pos[1] - max_eye_h_m * scale, in->player_pos[1] - min_eye_h_m * scale);\n"
         "        }\n"
         "        else\n"
         "        {\n"
         "            rm_eye[1] = Clamp(rm_eye[1], in->player_pos[1] + min_eye_h_m * scale, in->player_pos[1] + max_eye_h_m * scale);\n"
         "        }\n"
         "    }"),
    ])

# 5. map_camera.c (UE5 + BT right stick + resync + Finder Touch Aiming!)
mc = pick("map_camera.c")
if "MioPan_Ue5SetWaterHeight" not in mc.read_text(encoding="utf-8"):
    patch_one(mc, [
        ("mc_inc_ue5",
         '#include "../../miopan/rendering/miopan_scenery.h"\n',
         '#include "../../miopan/rendering/miopan_scenery.h"\n'
         '#include "../../miopan/rendering/miopan_ue5_pipeline.h"\n'
         '#ifdef __cplusplus\nextern "C" { void MioPan_InputGetRightStickRaw(float *, float *); }\n'
         '#else\nextern void MioPan_InputGetRightStickRaw(float *, float *);\n#endif\n'),
        ("mc_water_reset",
         "    MioPan_RemakeCamGetConfig(&cfg);\n"
         "    if (MioPan_RemakeCamEnabled() == 0 || FirstPersonEnabled() != 0 ||\n"
         "        GetSynchroModeFlg() != 0 || may_take == 0)\n"
         "    {\n"
         "        RemakeCameraYield();\n"
         "        return;\n"
         "    }\n\n"
         "    MioPan_SceneryGather();",
         "    MioPan_RemakeCamGetConfig(&cfg);\n"
         "    if (MioPan_RemakeCamEnabled() == 0 || FirstPersonEnabled() != 0 ||\n"
         "        GetSynchroModeFlg() != 0 || may_take == 0)\n"
         "    {\n"
         "        RemakeCameraYield();\n"
         "        MioPan_TouchReset();\n"
         "        return;\n"
         "    }\n\n"
         "    MioPan_Ue5SetWaterHeight(plyr_wrk.cmn_wrk.mbox.pos[1]);\n"
         "    MioPan_SceneryGather();"),
        ("mc_bt_rstick",
         "    if (pad[0].id == 0x79)\n"
         "    {\n"
         "        stick_rx = ((float)pad[0].analog[0] - 128.0f) / 127.0f;\n"
         "        stick_ry = -((float)pad[0].analog[1] - 128.0f) / 127.0f;\n"
         "        if (opt_wrk.view_vertical == 1) { stick_ry = -stick_ry; }\n"
         "        stick_lx = ((float)pad[0].analog[2] - 128.0f) / 127.0f;\n"
         "        stick_ly = -((float)pad[0].analog[3] - 128.0f) / 127.0f;\n"
         "    }",
         "    if (pad[0].id == 0x79)\n"
         "    {\n"
         "        stick_rx = ((float)pad[0].analog[0] - 128.0f) / 127.0f;\n"
         "        stick_ry = -((float)pad[0].analog[1] - 128.0f) / 127.0f;\n"
         "        if (opt_wrk.view_vertical == 1) { stick_ry = -stick_ry; }\n"
         "        stick_lx = ((float)pad[0].analog[2] - 128.0f) / 127.0f;\n"
         "        stick_ly = -((float)pad[0].analog[3] - 128.0f) / 127.0f;\n"
         "    }\n"
         "    if (fabsf(stick_rx) < 0.01f && fabsf(stick_ry) < 0.01f)\n"
         "    {\n"
         "        float rs_x = 0.0f, rs_y = 0.0f;\n"
         "        MioPan_InputGetRightStickRaw(&rs_x, &rs_y);\n"
         "        stick_rx = rs_x;\n"
         "        stick_ry = -rs_y;\n"
         "        if (opt_wrk.view_vertical == 1) { stick_ry = -stick_ry; }\n"
         "    }"),
    ])

if "s_remake_resync_after_cut" not in mc.read_text(encoding="utf-8"):
    patch_one(mc, [
        ("mc_resync_var",
         "static int         s_remake_prev_mode;\n",
         "static int         s_remake_prev_mode;\nstatic int         s_remake_resync_after_cut;\n"),
        ("mc_resync_yield",
         "    MioPan_RemakeCamYield();\n    s_remake_prev_mode = (int)plyr_wrk.cmn_wrk.mode;",
         "    if (map_camera_ctrl.EventCamFlg != 0 || app_camera.mode != MAP_CAM_MODE_NORMAL)\n"
         "    {\n        s_remake_resync_after_cut = 1;\n    }\n"
         "    MioPan_RemakeCamYield();\n    s_remake_prev_mode = (int)plyr_wrk.cmn_wrk.mode;"),
        ("mc_resync_gather",
         "    MioPan_Ue5SetWaterHeight(plyr_wrk.cmn_wrk.mbox.pos[1]);\n    MioPan_SceneryGather();",
         "    MioPan_Ue5SetWaterHeight(plyr_wrk.cmn_wrk.mbox.pos[1]);\n"
         "    if (s_remake_resync_after_cut != 0)\n    {\n"
         "        MioPan_RemakeCamReset(plyr_wrk.cmn_wrk.mbox.rot[1]);\n"
         "        s_remake_resync_after_cut = 0;\n    }\n"
         "    if (MioPan_Forecasting() == 0) { MioPan_SceneryGather(); }"),
        ("mc_locked_event_guard",
         "                    RemakeCameraCtrl(app_camera.mode == MAP_CAM_MODE_NORMAL &&\n"
         "                                     pMcCtrl->CamTarget == 0,\n"
         "                                     pMcCtrl, walks);",
         "                    RemakeCameraCtrl(app_camera.mode == MAP_CAM_MODE_NORMAL &&\n"
         "                                     pMcCtrl->CamTarget == 0 &&\n"
         "                                     (pMcCtrl->EventCamFlg == 0 || walks != 0 ||\n"
         "                                      EventCameraGetDoor() != -1),\n"
         "                                     pMcCtrl, walks);"),
        ("mc_resync_posed",
         "MIOPAN_POSED(s_remake_prev_mode);",
         "MIOPAN_POSED(s_remake_prev_mode);\nMIOPAN_POSED(s_remake_resync_after_cut);"),
    ])

if "FinderTouchLookCtrl" not in mc.read_text(encoding="utf-8"):
    patch_one(mc, [
        ("mc_finder_touch_fn",
         "static int PlayerWalksUnderEventCamera(void)",
         "static void FinderTouchLookCtrl(void)\n{\n"
         "    MioPan_RemakeCamConfig cfg;\n"
         "    MioPan_TouchState      touch;\n"
         "    const float            fp_limit = 60.0f * (3.14159265358979323846f / 180.0f);\n"
         "    if (s_remake_touch_init == 0)\n"
         "    {\n"
         "        MioPan_TouchInit();\n"
         "        s_remake_touch_init = 1;\n"
         "    }\n"
         "    if (MioPan_Forecasting() != 0) { return; }\n"
         "    MioPan_RemakeCamGetConfig(&cfg);\n"
         "    MioPan_TouchConsumeFrame(&touch);\n"
         "    if (MioPan_RemakeCamEnabled() != 0 && FirstPersonEnabled() == 0 &&\n"
         "        plyr_wrk.cmn_wrk.st.cond != 1 && plyr_wrk.cmn_wrk.st.cond != 3)\n"
         "    {\n"
         "        const float sy = (cfg.sensitivity * cfg.sensitivity_yaw > 0.05f ? cfg.sensitivity * cfg.sensitivity_yaw : 0.05f) * 0.70f;\n"
         "        const float sp = (cfg.sensitivity * cfg.sensitivity_pitch > 0.05f ? cfg.sensitivity * cfg.sensitivity_pitch : 0.05f) * 0.70f;\n"
         "        const float ps = (cfg.invert_y != 0) ? -1.0f : 1.0f;\n"
         "        plyr_wrk.cmn_wrk.mbox.rot[1] += touch.look_delta_yaw * sy;\n"
         "        RotLimitChk(&plyr_wrk.cmn_wrk.mbox.rot[1]);\n"
         "        plyr_wrk.frot_x += touch.look_delta_pitch * sp * ps;\n"
         "        if (plyr_wrk.frot_x > fp_limit)       { plyr_wrk.frot_x = fp_limit; }\n"
         "        else if (plyr_wrk.frot_x < -fp_limit) { plyr_wrk.frot_x = -fp_limit; }\n"
         "        MioPan_RemakeCamSyncPose(plyr_wrk.cmn_wrk.mbox.rot[1], plyr_wrk.frot_x);\n"
         "    }\n"
         "}\n\nstatic int PlayerWalksUnderEventCamera(void)"),
        ("mc_finder_touch_call",
         "        else if (plyr_wrk.cmn_wrk.mode == PLMODE_FINDER)\n"
         "        {\n"
         "            FinderModeCameraCtrl();\n"
         "            FirstPersonFinderCtrl();\n"
         "            ThirdPersonCameraYield();\n"
         "            RemakeCameraYield();\n"
         "        }",
         "        else if (plyr_wrk.cmn_wrk.mode == PLMODE_FINDER)\n"
         "        {\n"
         "            FinderTouchLookCtrl();\n"
         "            FinderModeCameraCtrl();\n"
         "            FirstPersonFinderCtrl();\n"
         "            ThirdPersonCameraYield();\n"
         "            RemakeCameraYield();\n"
         "            s_remake_resync_after_cut = 0;\n"
         "        }"),
    ])

# 6. miopan_touch_controls.cpp (spike clamp + tremor deadzone + calm vertical ratio)
tc = pick("miopan_touch_controls.cpp")
if "0.0012f" not in tc.read_text(encoding="utf-8"):
    patch_one(tc, [
        ("tc_look_filter",
         "        if (g_touch.look_active && id == g_touch.look_finger)\n"
         "        {\n"
         "            g_touch.look_accum_yaw += event->tfinger.dx * g_touch.look_sensitivity;\n"
         "            g_touch.look_accum_pitch -= event->tfinger.dy * g_touch.look_sensitivity * 0.75f;\n"
         "            return 1;\n"
         "        }",
         "        if (g_touch.look_active && id == g_touch.look_finger)\n"
         "        {\n"
         "            const float dx = Clamp(event->tfinger.dx, -0.10f, 0.10f);\n"
         "            const float dy = Clamp(event->tfinger.dy, -0.10f, 0.10f);\n"
         "            if (std::fabs(dx) > 0.0012f)\n"
         "            {\n"
         "                g_touch.look_accum_yaw += dx * g_touch.look_sensitivity;\n"
         "            }\n"
         "            if (std::fabs(dy) > 0.0012f)\n"
         "            {\n"
         "                g_touch.look_accum_pitch -= dy * g_touch.look_sensitivity * 0.55f;\n"
         "            }\n"
         "            return 1;\n"
         "        }"),
    ])

# 7. miopan_ui.cpp
ui = pick("miopan_ui.cpp")
if "MioPanRemakeCam::DrawImGuiControls" not in ui.read_text(encoding="utf-8"):
    cam_h = pick("miopan_remake_camera.h")
    rel_cam = os.path.relpath(cam_h, ui.parent).replace("\\", "/")
    patch_one(ui, [
        ("inc_cam", '#include "../rendering/miopan_ue5_pipeline.h"\n',
         f'#include "../rendering/miopan_ue5_pipeline.h"\n#include "{rel_cam}"\n'),
        ("cam_panel",
         '        if (ImGui::CollapsingHeader("UE5 Nocturnal / Katana",\n                                    ImGuiTreeNodeFlags_DefaultOpen))\n        {\n            MioPanUe5Pipeline::DrawImGuiControls();\n        }',
         '        if (ImGui::CollapsingHeader("Remake Camera (360 / Offset)",\n                                    ImGuiTreeNodeFlags_DefaultOpen))\n        {\n            MioPanRemakeCam::DrawImGuiControls();\n        }\n'
         '        if (ImGui::CollapsingHeader("UE5 Nocturnal / Katana",\n                                    ImGuiTreeNodeFlags_DefaultOpen))\n        {\n            MioPanUe5Pipeline::DrawImGuiControls();\n        }'),
    ])

# 8. Auto-fix & static safety check for player.c + camera files
pc = pick("player.c")
p_raw = pc.read_bytes().decode("utf-8")
p_crlf = "\r\n" in p_raw
p_txt = p_raw.replace("\r\n", "\n")
p_changed = False

for tag, old, new in [
    ("posed_split",
     "MIOPAN_POSED(ds); MIOPAN_POSED(rs); MIOPAN_POSED(keep_rot); MIOPAN_POSED(no_rot_cng2);",
     "MIOPAN_POSED(ds);\n    MIOPAN_POSED(rs);\n    MIOPAN_POSED(keep_rot);\n    MIOPAN_POSED(no_rot_cng2);"),
    ("fade_bg_fields",
     "SQAR_DAT fade_bg = { 0, 0, 640, 448, 0, 0xff, 0xff, 0xff, 0 };",
     "SQAR_DAT fade_bg;\n    fade_bg.w = 640; fade_bg.h = 448; fade_bg.x = 0; fade_bg.y = 0;\n"
     "    fade_bg.pri = 0; fade_bg.r = 0xff; fade_bg.g = 0xff; fade_bg.b = 0xff; fade_bg.alpha = 0;"),
    ("look_at_fields",
     "LOOK_AT_PARAM param = { {0}, 0.4f, 0.05f, 0.005f };",
     "LOOK_AT_PARAM param;\n    param.eye_spd = 0.4f; param.head_spd = 0.05f; param.chest_spd = 0.005f;"),
    ("rcng_clean",
     "rcng = (rot <= 0.0f) ? (rot = fabsf(rot), -step) : step;",
     "rcng = step;\n    if (rot <= 0.0f) { rot = fabsf(rot); rcng = -step; }"),
]:
    if old in p_txt:
        p_txt = p_txt.replace(old, new, 1)
        p_changed = True
        print(f"OK player.c [{tag}]")

if p_changed:
    if p_crlf:
        p_txt = p_txt.replace("\n", "\r\n")
    pc.write_bytes(p_txt.encode("utf-8"))

for fname in ("player.c", "map_camera.c", "n_plyr_camera.c", "miopan_remake_camera.cpp"):
    fp = pick(fname)
    for ln_no, ln in enumerate(fp.read_text(encoding="utf-8").splitlines(), 1):
        if ln.count("MIOPAN_POSED(") > 1:
            raise RuntimeError(f"{fp}:{ln_no} has multiple MIOPAN_POSED() on one line: {ln.strip()}")
print("OK static MIOPAN_POSED check passed")

print("SELESAI: p5_remake_visuals.py")
import os
import re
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
            raise RuntimeError(f"{path} [{tag}] matched {n}x")
        text = text.replace(old, new, 1)
        print(f"OK {path.name} [{tag}]")
    if crlf:
        text = text.replace("\n", "\r\n")
    path.write_bytes(text.encode("utf-8"))

def patch_android_storage():
    mf = pick("AndroidManifest.xml.in")
    if "MANAGE_EXTERNAL_STORAGE" not in mf.read_text(encoding="utf-8"):
        patch_one(mf, [
            ("perms",
             '    <uses-permission android:name="android.permission.VIBRATE" />',
             '    <uses-permission android:name="android.permission.VIBRATE" />\n'
             '    <uses-permission android:name="android.permission.READ_EXTERNAL_STORAGE" />\n'
             '    <uses-permission android:name="android.permission.WRITE_EXTERNAL_STORAGE" />\n'
             '    <uses-permission android:name="android.permission.MANAGE_EXTERNAL_STORAGE" />'),
            ("legacy",
             '        android:extractNativeLibs="true"',
             '        android:extractNativeLibs="true"\n'
             '        android:requestLegacyExternalStorage="true"'),
        ])

    mp = pick("miopan_paths.cpp")
    if "PublicAndroidRoot" not in mp.read_text(encoding="utf-8"):
        PUB_FN = (
            "#ifdef __ANDROID__\n"
            "std::string PublicAndroidRoot()\n"
            "{\n"
            '    const std::string pub = "/storage/emulated/0/Download/MioPan";\n'
            "    std::error_code ec;\n"
            '    std::filesystem::create_directories(std::filesystem::u8path(pub + "/iso"), ec);\n'
            "    if (!ec)\n"
            "    {\n"
            '        std::filesystem::create_directories(std::filesystem::u8path(pub + "/textures"), ec);\n'
            '        std::filesystem::create_directories(std::filesystem::u8path(pub + "/glb"), ec);\n'
            "        ec.clear();\n"
            '        const std::string probe = pub + "/.miopan_write_test";\n'
            '        SDL_IOStream *io = SDL_IOFromFile(probe.c_str(), "wb");\n'
            "        if (io != nullptr)\n"
            "        {\n"
            "            SDL_CloseIO(io);\n"
            "            std::filesystem::remove(std::filesystem::u8path(probe), ec);\n"
            "            return pub;\n"
            "        }\n"
            "    }\n"
            "    return std::string();\n"
            "}\n"
            "#endif\n\n"
            "std::string ComputeUserDir()"
        )
        USER_OLD = (
            "std::string ComputeUserDir()\n"
            "{\n"
            "    MioPan_StorageEnsureLayout();\n"
            "    const std::string dir = WithTrailingSlash(MioPan_StorageRootDir());"
        )
        USER_NEW = (
            "std::string ComputeUserDir()\n"
            "{\n"
            "    MioPan_StorageEnsureLayout();\n"
            "#ifdef __ANDROID__\n"
            "    const std::string pub = PublicAndroidRoot();\n"
            "    const std::string dir = WithTrailingSlash(!pub.empty() ? pub : MioPan_StorageRootDir());\n"
            "#else\n"
            "    const std::string dir = WithTrailingSlash(MioPan_StorageRootDir());\n"
            "#endif"
        )
        ISO_OLD = (
            "std::string FindIsoInStorageDir()\n"
            "{\n"
            "    MioPan_StorageEnsureLayout();\n"
            "    const std::string iso_dir = WithTrailingSlash(MioPan_StorageIsoDir());\n"
            "    std::error_code ec;\n"
            "    const std::filesystem::path dir_path = std::filesystem::u8path(iso_dir);\n"
            "    if (!std::filesystem::is_directory(dir_path, ec))\n"
            "    {\n"
            "        return std::string();\n"
            "    }\n"
            "    for (const auto &entry : std::filesystem::directory_iterator(dir_path, ec))\n"
            "    {\n"
            "        if (ec)\n"
            "        {\n"
            "            break;\n"
            "        }\n"
            "        if (!entry.is_regular_file(ec))\n"
            "        {\n"
            "            continue;\n"
            "        }\n"
            "        const auto utf8 = entry.path().u8string();\n"
            "        const std::string full_path(reinterpret_cast<const char *>(utf8.data()), utf8.size());\n"
            "        if (!EndsWithIso(full_path))\n"
            "        {\n"
            "            continue;\n"
            "        }\n"
            "        MioPanIso9660::Entry archive;\n"
            "        if (FindArchiveInImage(full_path, archive) == MIOPAN_GAMEFILE_OK)\n"
            "        {\n"
            "            return ForwardSlashes(full_path);\n"
            "        }\n"
            "    }\n"
            "    return std::string();\n"
            "}"
        )
        ISO_NEW = (
            "std::string FindIsoInStorageDir()\n"
            "{\n"
            "    MioPan_StorageEnsureLayout();\n"
            "    std::vector<std::string> iso_dirs;\n"
            "    iso_dirs.push_back(WithTrailingSlash(MioPan_StorageIsoDir()));\n"
            "#ifdef __ANDROID__\n"
            '    iso_dirs.push_back("/storage/emulated/0/Download/MioPan/iso/");\n'
            '    iso_dirs.push_back("/storage/emulated/0/Download/MioPan/");\n'
            '    iso_dirs.push_back("/storage/emulated/0/MioPan/iso/");\n'
            '    iso_dirs.push_back("/storage/emulated/0/MioPan/");\n'
            '    iso_dirs.push_back("/storage/emulated/0/Download/");\n'
            "#endif\n"
            "    for (const std::string &iso_dir : iso_dirs)\n"
            "    {\n"
            "        std::error_code ec;\n"
            "        const std::filesystem::path dir_path = std::filesystem::u8path(iso_dir);\n"
            "        if (!std::filesystem::is_directory(dir_path, ec))\n"
            "        {\n"
            "            continue;\n"
            "        }\n"
            "        std::filesystem::recursive_directory_iterator it(\n"
            "            dir_path,\n"
            "            std::filesystem::directory_options::skip_permission_denied,\n"
            "            ec);\n"
            "        std::filesystem::recursive_directory_iterator end;\n"
            "        for (; it != end; it.increment(ec))\n"
            "        {\n"
            "            if (ec) { ec.clear(); continue; }\n"
            "            if (it.depth() >= 2) it.disable_recursion_pending();\n"
            "            if (!it->is_regular_file(ec)) { ec.clear(); continue; }\n"
            "            const auto utf8 = it->path().u8string();\n"
            "            const std::string full_path(reinterpret_cast<const char *>(utf8.data()), utf8.size());\n"
            "            if (!EndsWithIso(full_path)) continue;\n"
            "            MioPanIso9660::Entry archive;\n"
            "            if (FindArchiveInImage(full_path, archive) == MIOPAN_GAMEFILE_OK)\n"
            "                return ForwardSlashes(full_path);\n"
            "        }\n"
            "    }\n"
            "    return std::string();\n"
            "}"
        )
        DISC_OLD = (
            "std::string DiscoverDataDir()\n"
            "{\n"
            "    const std::string iso_dir = WithTrailingSlash(MioPan_StorageIsoDir());\n"
            "    if (LooksLikeDataRoot(iso_dir))\n"
            "    {\n"
            "        return iso_dir;\n"
            "    }"
        )
        DISC_NEW = (
            "std::string DiscoverDataDir()\n"
            "{\n"
            "    const std::string iso_dir = WithTrailingSlash(MioPan_StorageIsoDir());\n"
            "    if (LooksLikeDataRoot(iso_dir))\n"
            "    {\n"
            "        return iso_dir;\n"
            "    }\n"
            "#ifdef __ANDROID__\n"
            '    for (const char *pub_dir : {\n'
            '             "/storage/emulated/0/Download/MioPan/iso/",\n'
            '             "/storage/emulated/0/Download/MioPan/",\n'
            '             "/storage/emulated/0/MioPan/iso/",\n'
            '             "/storage/emulated/0/MioPan/",\n'
            '             "/storage/emulated/0/Download/",\n'
            "         })\n"
            "    {\n"
            "        if (LooksLikeDataRoot(pub_dir)) return pub_dir;\n"
            "    }\n"
            "    {\n"
            "        std::error_code ec;\n"
            '        const std::filesystem::path dl = std::filesystem::u8path("/storage/emulated/0/Download");\n'
            "        for (const auto &entry : std::filesystem::directory_iterator(\n"
            "                 dl, std::filesystem::directory_options::skip_permission_denied, ec))\n"
            "        {\n"
            "            if (ec) break;\n"
            "            if (!entry.is_directory(ec)) continue;\n"
            "            const auto utf8 = entry.path().u8string();\n"
            "            const std::string sub(reinterpret_cast<const char *>(utf8.data()), utf8.size());\n"
            "            if (LooksLikeDataRoot(sub)) return WithTrailingSlash(sub);\n"
            "        }\n"
            "    }\n"
            "#endif"
        )
        patch_one(mp, [
            ("pub_fn", "std::string ComputeUserDir()", PUB_FN),
            ("user_dir", USER_OLD, USER_NEW),
            ("iso_dir", ISO_OLD, ISO_NEW),
            ("disc_dir", DISC_OLD, DISC_NEW),
        ])

    mp_h = pick("miopan_paths.h")
    for target in ("miopan_texture_override.cpp", "miopan_glb_head_inject.cpp"):
        for f in Path(".").rglob(target):
            s = f.read_text(encoding="utf-8")
            if "MioPan_StorageRootDir" in s:
                if "miopan_paths.h" not in s:
                    rel_h = os.path.relpath(mp_h, f.parent).replace("\\", "/")
                    s = f'#include "{rel_h}"\n' + s
                s = s.replace("MioPan_StorageRootDir()", "MioPan_PathUserDir()")
                f.write_text(s, encoding="utf-8")
                print(f"OK {f}: StorageRootDir -> PathUserDir")
              def patch_regex(rel, patterns, add_stdint=False):
    p = Path(rel)
    if not p.exists():
        print(f"SKIP (not found): {rel}")
        return
    s = p.read_text(encoding="utf-8")
    total = 0
    for pat, rep in patterns:
        s, n = re.subn(pat, rep, s)
        total += n
    if add_stdint and "stdint.h" not in s and "cstdint" not in s:
        s = "#include <stdint.h>\n" + s
    p.write_text(s, encoding="utf-8")
    print(f"OK {rel}: {total} replacements")

def patch_zerorom():
    patch_regex("zero_rom/zero2np/src/graphics/graph3d/g3dDebug.c", [
        (r"\(int\)\(pVC \+ 1\)", "(int)(uintptr_t)(pVC + 1)"),
        (r"\(int\)piNext\b", "(int)(uintptr_t)piNext"),
        (r"\(int\)piCur\b", "(int)(uintptr_t)piCur"),
        (r"\(int\)pDmaPacket\b", "(int)(uintptr_t)pDmaPacket"),
        (r"\(int\)pSendData\b", "(int)(uintptr_t)pSendData"),
        (r"\(u_int\)packet\.pBase\b", "(u_int)(uintptr_t)packet.pBase"),
        (r"(sceVif1PkInit\([^\n]*?)\(u_int\)\s*(?!\(uintptr_t\))", r"\1(u_int)(uintptr_t)"),
    ], add_stdint=True)
    patch_regex("zero_rom/zero2np/src/graphics/graph3d/g3dGsWrapper.c", [
        (r"\(u_int\)pGT\b", "(u_int)(uintptr_t)pGT"),
        (r"\(int\)sp\b", "(int)(uintptr_t)sp"),
        (r"\(u_int\)sp\b", "(u_int)(uintptr_t)sp"),
        (r"\(u_int\)dstaddr\b", "(u_int)(uintptr_t)dstaddr"),
    ], add_stdint=True)
    patch_regex("zero_rom/zero2np/src/graphics/graph3d/gra3dDma.c", [
        (r"\(unsigned int\)pMSTop\b", "(unsigned int)(uintptr_t)pMSTop"),
        (r"\(unsigned int\)pMS\b", "(unsigned int)(uintptr_t)pMS"),
    ], add_stdint=True)
    patch_regex("zero_rom/zero2np/src/graphics/movie/movie.c", [
        (r"\(int\)ret\b", "(int)(uintptr_t)ret"),
    ], add_stdint=True)
    patch_regex("zero_rom/zero2np/src/outgame/mission_ctl.c", [
        (r"\bstatic\s+(int\s+Mis(?:St|En)Sub(?:Init|LoadWait|Exec|End|Miss|AllClear|AllClearS)\s*\()", r"\1"),
    ])
    patch_regex("zero_rom/zero2np/src/system/iop/iop.c", [
        (r"(sceSifSetDmaIntr\(&dat,\s*1,\s*)_intr_SifSetDma\b", r"\1(void *)_intr_SifSetDma"),
        (r"(sceSdSetTransIntrHandler\(core,\s*)_intr_SignalTransCore\b", r"\1(void *)_intr_SignalTransCore"),
    ])
    patch_regex("zero_rom/zero2np/src/system/iop/iop_load.c", [
        (r"(sceSdSetTransIntrHandler\(trans_spu_core,\s*)_intr_SignalTransCore\b", r"\1(void *)_intr_SignalTransCore"),
    ])
    patch_regex("zero_rom/zero2np/src/system/iop/iop_pcmstream.c", [
        (r"(sceSdSetTransIntrHandler\(stp->trans_core,\s*)_intr_SignalSema\b", r"\1(void *)_intr_SignalSema"),
    ])
    patch_regex("zero_rom/zero2np/src/system/iop/iop_snd.c", [
        (r"(sceSdSetTransIntrHandler\(trans_spu_core,\s*)_intr_SignalTransCore\b", r"\1(void *)_intr_SignalTransCore"),
        (r"\(unsigned int\)si->stop_block\b", "(unsigned int)(uintptr_t)si->stop_block"),
        (r"\(int\)si->stop_block\b", "(int)(uintptr_t)si->stop_block"),
    ], add_stdint=True)
    patch_regex("zero_rom/zero2np/src/system/iop/iop_stream.c", [
        (r"(sceSdSetSpu2IntrHandler\()_intr_SignalSemaSPUAdrs\b", r"\1(void *)_intr_SignalSemaSPUAdrs"),
        (r"(sceSdSetTransIntrHandler\(trans_core,\s*)_intr_SignalTransCore\b", r"\1(void *)_intr_SignalTransCore"),
    ])
    patch_regex("zero_rom/zero2np/src/system/playpss/playpss.c", [
        (r"\(int\)setLoadImageTags\(", "(int)(uintptr_t)setLoadImageTags("),
    ], add_stdint=True)

def patch_renderer():
    path = pick("miopan_renderer.cpp")
    if "miopan_ue5_pipeline.h" in path.read_text(encoding="utf-8"):
        print(f"SKIP {path}: already patched")
        return
    UE5_CTX = (
        "void FillUe5FrameContext(MioPan_Ue5FrameContext *out,\n"
        "                         SDL_GPUTexture *scene_color,\n"
        "                         SDL_GPUTexture *scene_depth,\n"
        "                         SDL_GPUTexture *final_output,\n"
        "                         Uint32 render_width, Uint32 render_height)\n"
        "{\n"
        "    if (out == nullptr) return;\n"
        "    *out = {};\n"
        "    out->width = render_width;\n"
        "    out->height = render_height;\n"
        "    out->scene_color = scene_color;\n"
        "    out->scene_depth = scene_depth;\n"
        "    out->final_output = final_output;\n"
        "    out->near_plane_m = 0.2f;\n"
        "    out->far_plane_m = 130.0f;\n"
        "    out->moon_screen_uv[0] = 0.5f;\n"
        "    out->moon_screen_uv[1] = 0.5f;\n"
        "    out->moon_visible = 0.0f;\n"
        "    if (!g_3d_camera_valid)\n"
        "    {\n"
        "        out->view_proj[0] = out->view_proj[5] = out->view_proj[10] = out->view_proj[15] = 1.0f;\n"
        "        out->inv_view_proj[0] = out->inv_view_proj[5] = out->inv_view_proj[10] = out->inv_view_proj[15] = 1.0f;\n"
        "        return;\n"
        "    }\n"
        "    double eye[3];\n"
        "    ViewMatrixEye(g_3d_view, eye);\n"
        "    out->camera_pos[0] = (float)eye[0];\n"
        "    out->camera_pos[1] = (float)eye[1];\n"
        "    out->camera_pos[2] = (float)eye[2];\n"
        "    std::memcpy(out->view_proj, g_3d_view_projection, sizeof(out->view_proj));\n"
        "    double vp_d[16], inv_vp_d[16];\n"
        "    for (int i = 0; i < 16; i++) vp_d[i] = (double)g_3d_view_projection[i];\n"
        "    if (InvertMatrix4(vp_d, inv_vp_d))\n"
        "        for (int i = 0; i < 16; i++) out->inv_view_proj[i] = (float)inv_vp_d[i];\n"
        "    const float *p = g_3d_projection;\n"
        "    if (p[2] == 0.0f && p[6] == 0.0f && p[3] == 0.0f && p[7] == 0.0f &&\n"
        "        p[11] == 1.0f && p[15] == 0.0f && p[10] < 0.0f && p[14] > 0.0f)\n"
        "    {\n"
        "        const float near_w = p[14] / (1.0f - p[10]);\n"
        "        const float far_w = -p[14] / p[10];\n"
        "        if (std::isfinite(near_w) && std::isfinite(far_w) && near_w > 0.0f && far_w > near_w)\n"
        "        {\n"
        "            out->near_plane_m = near_w * 0.002f;\n"
        "            out->far_plane_m = far_w * 0.002f;\n"
        "        }\n"
        "    }\n"
        "}\n\n"
    )
    TEX_NEW = (
        "    int tex_w = 1 << tex0->TW;\n"
        "    int tex_h = 1 << tex0->TH;\n"
        "    std::vector<unsigned char> rgba = MioPan::GS::TakeDownloadedTexture();\n"
        "    unsigned char *override_rgba = nullptr;\n"
        "    int override_w = 0, override_h = 0;\n"
        "    if (MioPan_TexOverrideProcessRgba(hash, rgba.data(), tex_w, tex_h,\n"
        "                                      &override_rgba, &override_w, &override_h) != 0 &&\n"
        "        override_rgba != nullptr)\n"
        "    {\n"
        "        if (override_w > 0 && override_h > 0 &&\n"
        "            (size_t)override_w <= std::numeric_limits<size_t>::max() / 4u / (size_t)override_h)\n"
        "        {\n"
        "            const size_t n = (size_t)override_w * (size_t)override_h * 4u;\n"
        "            rgba.assign(override_rgba, override_rgba + n);\n"
        "            tex_w = override_w;\n"
        "            tex_h = override_h;\n"
        "        }\n"
        "        MioPan_TexOverrideFreeBuffer(override_rgba);\n"
        "    }\n"
        "    TextureEntry *entry = CreatePendingTexture(hash, tex_w, tex_h, std::move(rgba));"
    )
    DEPTH_OLD = (
        "    SDL_GPUTextureCreateInfo info{};\n"
        "    info.type = SDL_GPU_TEXTURETYPE_2D;\n"
        "    info.format = g_depth_format;\n"
        "    info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;\n"
        "    info.width = width;"
    )
    DEPTH_NEW = (
        "    SDL_GPUTextureUsageFlags depth_usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;\n"
        "    if (sample_count <= 1 &&\n"
        "        SDL_GPUTextureSupportsFormat(g_device, g_depth_format, SDL_GPU_TEXTURETYPE_2D,\n"
        "            SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER))\n"
        "    {\n"
        "        depth_usage |= SDL_GPU_TEXTUREUSAGE_SAMPLER;\n"
        "    }\n"
        "    SDL_GPUTextureCreateInfo info{};\n"
        "    info.type = SDL_GPU_TEXTURETYPE_2D;\n"
        "    info.format = g_depth_format;\n"
        "    info.usage = depth_usage;\n"
        "    info.width = width;"
    )
    BRIDGE = (
        "\nint MioPan_RendererGet3DCamera(float out_view[16], float out_projection[16],\n"
        "                               float out_view_projection[16])\n"
        "{\n"
        "    if (!g_3d_camera_valid) return 0;\n"
        "    if (out_view != nullptr) std::memcpy(out_view, g_3d_view, sizeof(g_3d_view));\n"
        "    if (out_projection != nullptr)\n"
        "        std::memcpy(out_projection, g_3d_projection, sizeof(g_3d_projection));\n"
        "    if (out_view_projection != nullptr)\n"
        "        std::memcpy(out_view_projection, g_3d_view_projection, sizeof(g_3d_view_projection));\n"
        "    return 1;\n"
        "}\n\n"
        "int MioPan_RendererGetPlanarMirrorViewProj(float y_water, int y_down_world,\n"
        "                                           float out_mirror_vp[16])\n"
        "{\n"
        "    if (!g_3d_camera_valid || out_mirror_vp == nullptr) return 0;\n"
        "    MioPan_Ue5BuildMirrorViewProj(g_3d_view, g_3d_projection, y_water, y_down_world, out_mirror_vp);\n"
        "    return 1;\n"
        "}\n\n"
        "SDL_GPUTexture *MioPan_RendererGetUe5PlanarTarget(unsigned int scene_w, unsigned int scene_h)\n"
        "{\n"
        "    if (!EnsureRenderer() || scene_w == 0 || scene_h == 0) return nullptr;\n"
        "    return MioPan_Ue5GetPlanarTarget((Uint32)scene_w, (Uint32)scene_h);\n"
        "}"
    )
    patch_one(path, [
        ("inc", '#include "miopan_rt_bvh.h"\n',
         '#include "miopan_rt_bvh.h"\n#include "miopan_glb_head_inject.h"\n'
         '#include "miopan_texture_override.h"\n#include "miopan_ue5_pipeline.h"\n'),
        ("shut", "    ReleaseDepthProbeResources();\n    ReleaseRayTracingResources();\n"
         "    ReleaseCachedShaders();\n    ReleasePresentResources();\n}",
         "    ReleaseDepthProbeResources();\n    ReleaseRayTracingResources();\n"
         "    ReleaseCachedShaders();\n    ReleasePresentResources();\n"
         "    MioPan_Ue5Shutdown();\n    MioPan_GlbHeadShutdown();\n    MioPan_TexOverrideShutdown();\n}"),
        ("init", "    std::atexit(ShutdownMeshCache);\n",
         "    MioPan_TexOverrideInit();\n"
         '    if (MioPan_GlbHeadInit(g_device, g_scene_format, g_depth_format) == 0)\n'
         '        SDL_Log("MioPan: GLB head injection init failed; continuing");\n'
         '    if (MioPan_Ue5Init(g_device, g_scene_format, g_depth_format) == 0)\n'
         '        SDL_Log("MioPan: UE5 pipeline init failed; continuing");\n'
         "    std::atexit(ShutdownMeshCache);\n"),
        ("tex", "    std::vector<unsigned char> rgba = MioPan::GS::TakeDownloadedTexture();\n"
         "    TextureEntry *entry = CreatePendingTexture(\n"
         "        hash, 1 << tex0->TW, 1 << tex0->TH, std::move(rgba));", TEX_NEW),
        ("depth_sampler", DEPTH_OLD, DEPTH_NEW),
        ("ctx_fn", "void RecordFramePasses(SDL_GPUCommandBuffer *cmd,",
         UE5_CTX + "void RecordFramePasses(SDL_GPUCommandBuffer *cmd,"),
        ("no_direct", "    bool render_direct = render_width == swapchain_width &&\n"
         "                         render_height == swapchain_height &&\n"
         "                         output_texture_format == g_scene_format;",
         "    bool render_direct = false;"),
        ("prep", "    g_uniforms.outputSize[1] = (float)swapchain_height;\n",
         "    g_uniforms.outputSize[1] = (float)swapchain_height;\n"
         '    if (g_frame_index <= 2) SDL_Log("MioPan dbg: GlbHeadPrepareFrame");\n'
         "    if (!repeat) MioPan_GlbHeadPrepareFrame(cmd);\n"
         "    MioPan_Ue5FrameContext ue5_ctx{};\n"
         "    FillUe5FrameContext(&ue5_ctx, scene_texture,\n"
         "                        depth_ready ? g_depth_texture : nullptr,\n"
         "                        scene_texture, render_width, render_height);\n"
         "    bool ue5_sky_drawn = false;\n"),
        ("sky", "            if (pass != nullptr)\n            {\n"
         "                DrawQueuedSprites(pass, cmd, render_width, render_height,",
         "            if (pass != nullptr)\n            {\n"
         "                if (!ue5_sky_drawn && !msaa_on)\n                {\n"
         '                    if (g_frame_index <= 2) SDL_Log("MioPan dbg: Ue5RenderSkyDome");\n'
         "                    MioPan_Ue5RenderSkyDome(cmd, pass, &ue5_ctx);\n"
         "                    ue5_sky_drawn = true;\n                }\n"
         "                DrawQueuedSprites(pass, cmd, render_width, render_height,"),
        ("post", "    if (!repeat)\n    {\n        *capture_recorded = RecordDisplayedPage(cmd, scene_texture,",
         "    if (!render_direct)\n    {\n"
         '        if (g_frame_index <= 2) SDL_Log("MioPan dbg: Ue5RenderPostPasses");\n'
         "        MioPan_Ue5RenderPostPasses(cmd, &ue5_ctx);\n    }\n"
         '    if (g_frame_index <= 2) SDL_Log("MioPan dbg: DisplayedPage/Mirror");\n'
         "    if (!repeat)\n    {\n        *capture_recorded = RecordDisplayedPage(cmd, scene_texture,"),
        ("ui_dbg", "    const bool rml_ready = MioPanRml::PrepareDrawData(g_frame_rml, cmd);",
         '    if (g_frame_index <= 2) SDL_Log("MioPan dbg: UI prepare");\n'
         "    const bool rml_ready = MioPanRml::PrepareDrawData(g_frame_rml, cmd);"),
        ("bridge", "        out[i].blend = (int)draw.blend_mode;\n    }\n    return count;\n}\n}",
         "        out[i].blend = (int)draw.blend_mode;\n    }\n    return count;\n}\n" + BRIDGE + "\n}"),
    ])

if __name__ == "__main__":
    patch_android_storage()
    patch_zerorom()
    patch_renderer()

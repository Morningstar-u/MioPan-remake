from pathlib import Path
import re

def pick(name):
    m = list(Path(".").rglob(name))
    if len(m) != 1:
        raise RuntimeError(f"Expected 1 {name}, found {m}")
    return m[0]

def edit_file(path, fn):
    raw = path.read_bytes().decode("utf-8")
    crlf = "\r\n" in raw
    text = raw.replace("\r\n", "\n")
    new_text = fn(text)
    if new_text != text:
        if crlf:
            new_text = new_text.replace("\n", "\r\n")
        path.write_bytes(new_text.encode("utf-8"))
        print(f"OK UPDATED: {path}")
    else:
        print(f"OK (no change): {path}")

def replace_once(text, old, new, tag):
    n = text.count(old)
    if n != 1:
        raise RuntimeError(f"[{tag}] matched {n}x (expected 1x)")
    return text.replace(old, new, 1)

# ---------------------------------------------------------------------------
# 1. AndroidManifest.xml.in
# ---------------------------------------------------------------------------
manifest = pick("AndroidManifest.xml.in")
def patch_manifest(t):
    if "MANAGE_EXTERNAL_STORAGE" not in t:
        t = replace_once(
            t,
            '<uses-permission android:name="android.permission.VIBRATE" />',
            '<uses-permission android:name="android.permission.VIBRATE" />\n'
            '    <uses-permission android:name="android.permission.READ_EXTERNAL_STORAGE" android:maxSdkVersion="32" />\n'
            '    <uses-permission android:name="android.permission.WRITE_EXTERNAL_STORAGE" android:maxSdkVersion="32" />\n'
            '    <uses-permission android:name="android.permission.MANAGE_EXTERNAL_STORAGE" />',
            "manifest_perm",
        )
    if "requestLegacyExternalStorage" not in t:
        t = replace_once(
            t,
            'android:label="@MIOPAN_ANDROID_LABEL@"\n',
            'android:label="@MIOPAN_ANDROID_LABEL@"\n        android:requestLegacyExternalStorage="true"\n',
            "manifest_legacy",
        )
    return t
edit_file(manifest, patch_manifest)

# ---------------------------------------------------------------------------
# 2. cmake/ffmpeg.cmake (Cross-compile static MPEG-2 decoder on Android)
# ---------------------------------------------------------------------------
ffmpeg_cmake = pick("ffmpeg.cmake")
def patch_ffmpeg_cmake(t):
    if "--enable-cross-compile" in t:
        return t
    ANDROID_FFMPEG_BLOCK = '''if(ANDROID)
    set(MIOPAN_ANDROID_FFMPEG_ROOT
            "${CMAKE_SOURCE_DIR}/extern/ffmpeg/android"
            CACHE PATH
            "Root containing Android FFmpeg prebuilt libraries, grouped by ABI.")
    set(MIOPAN_ANDROID_FFMPEG_INCLUDE_DIR ""
            CACHE PATH
            "Optional Android FFmpeg include directory containing libavcodec/avcodec.h.")
    set(MIOPAN_ANDROID_FFMPEG_LIBRARY ""
            CACHE FILEPATH
            "Optional path to a merged Android libffmpeg.so.")

    set(_android_ffmpeg_root "${MIOPAN_ANDROID_FFMPEG_ROOT}/${ANDROID_ABI}")
    set(FFMPEG_INCLUDE_DIR "")
    foreach(_inc_dir
            "${MIOPAN_ANDROID_FFMPEG_INCLUDE_DIR}"
            "${_android_ffmpeg_root}/include"
            "${MIOPAN_ANDROID_FFMPEG_ROOT}/include"
            "${MIOPAN_ANDROID_FFMPEG_ROOT}/ffmpeg/include"
            "${CMAKE_SOURCE_DIR}/extern/ffmpeg/include")
        if(_inc_dir AND EXISTS "${_inc_dir}/libavcodec/avcodec.h")
            set(FFMPEG_INCLUDE_DIR "${_inc_dir}")
            break()
        endif()
    endforeach()

    if(FFMPEG_INCLUDE_DIR)
        set(_android_lib_dirs
                "${_android_ffmpeg_root}/lib"
                "${_android_ffmpeg_root}"
                "${CMAKE_SOURCE_DIR}/extern/ffmpeg-android/${ANDROID_ABI}/lib"
                "${CMAKE_SOURCE_DIR}/extern/ffmpeg-android/${ANDROID_ABI}")

        set(_single_so "")
        if(MIOPAN_ANDROID_FFMPEG_LIBRARY)
            if(EXISTS "${MIOPAN_ANDROID_FFMPEG_LIBRARY}")
                set(_single_so "${MIOPAN_ANDROID_FFMPEG_LIBRARY}")
            else()
                message(FATAL_ERROR "Missing MIOPAN_ANDROID_FFMPEG_LIBRARY: ${MIOPAN_ANDROID_FFMPEG_LIBRARY}")
            endif()
        else()
            foreach(_lib_dir IN LISTS _android_lib_dirs)
                if(EXISTS "${_lib_dir}/libffmpeg.so")
                    set(_single_so "${_lib_dir}/libffmpeg.so")
                    break()
                endif()
            endforeach()
        endif()

        if(_single_so)
            add_library(ffmpeg SHARED IMPORTED)
            set_target_properties(ffmpeg PROPERTIES
                    IMPORTED_LOCATION "${_single_so}"
                    INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
                    INTERFACE_LINK_LIBRARIES "android;log")
            foreach(ffmpeg_lib IN LISTS MIOPAN_FFMPEG_LIBS)
                add_library(${ffmpeg_lib} INTERFACE IMPORTED)
                set_target_properties(${ffmpeg_lib} PROPERTIES
                        INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
                        INTERFACE_LINK_LIBRARIES ffmpeg)
            endforeach()
            set(MIOPAN_ANDROID_SHARED_LIB_TARGETS ffmpeg)
            set(MIOPAN_HAVE_FFMPEG ON)
            return()
        endif()

        set(_split_sos)
        set(_split_ok TRUE)
        foreach(ffmpeg_lib IN LISTS MIOPAN_FFMPEG_LIBS)
            set(_found_so "")
            foreach(_lib_dir IN LISTS _android_lib_dirs)
                if(EXISTS "${_lib_dir}/lib${ffmpeg_lib}.so")
                    set(_found_so "${_lib_dir}/lib${ffmpeg_lib}.so")
                    break()
                endif()
            endforeach()
            if(NOT _found_so)
                set(_split_ok FALSE)
                break()
            endif()
            list(APPEND _split_sos "${_found_so}")
        endforeach()

        if(_split_ok)
            foreach(ffmpeg_lib _so_path IN ZIP_LISTS MIOPAN_FFMPEG_LIBS _split_sos)
                add_library(${ffmpeg_lib} SHARED IMPORTED)
                set_target_properties(${ffmpeg_lib} PROPERTIES
                        IMPORTED_LOCATION "${_so_path}"
                        INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
                        INTERFACE_LINK_LIBRARIES "android;log")
            endforeach()
            set(MIOPAN_ANDROID_SHARED_LIB_TARGETS ${MIOPAN_FFMPEG_LIBS})
            set(MIOPAN_HAVE_FFMPEG ON)
            return()
        endif()
    endif()

    find_program(BASH_EXECUTABLE bash)
    find_program(MAKE_EXECUTABLE make)
    if(NOT BASH_EXECUTABLE OR NOT MAKE_EXECUTABLE)
        message(STATUS "FFmpeg Android: bash/make unavailable; building without video decoder.")
        return()
    endif()

    enable_language(C)
    include(FetchContent)
    include(ExternalProject)
    include(ProcessorCount)
    FetchContent_Declare(ffmpeg
            GIT_REPOSITORY https://github.com/FFmpeg/FFmpeg.git
            GIT_TAG n8.1
            GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(ffmpeg)

    if(ANDROID_ABI STREQUAL "arm64-v8a")
        set(_ffmpeg_arch "aarch64")
        set(_ffmpeg_triple "aarch64-linux-android")
    elseif(ANDROID_ABI STREQUAL "armeabi-v7a")
        set(_ffmpeg_arch "arm")
        set(_ffmpeg_triple "armv7a-linux-androideabi")
    elseif(ANDROID_ABI STREQUAL "x86_64")
        set(_ffmpeg_arch "x86_64")
        set(_ffmpeg_triple "x86_64-linux-android")
    else()
        set(_ffmpeg_arch "x86")
        set(_ffmpeg_triple "i686-linux-android")
    endif()

    set(_ffmpeg_target "${CMAKE_C_COMPILER_TARGET}")
    if(NOT _ffmpeg_target)
        set(_ffmpeg_target "${_ffmpeg_triple}${ANDROID_PLATFORM_LEVEL}")
    endif()
    set(_ffmpeg_cflags "--target=${_ffmpeg_target} --sysroot=${CMAKE_SYSROOT} -fPIC -O2")
    set(_ffmpeg_ldflags "--target=${_ffmpeg_target} --sysroot=${CMAKE_SYSROOT}")
    if(ANDROID_ABI STREQUAL "x86" OR ANDROID_ABI STREQUAL "x86_64")
        set(_ffmpeg_asm_opt "--disable-x86asm")
    else()
        set(_ffmpeg_asm_opt "--enable-neon")
    endif()

    find_program(_ffmpeg_ar NAMES llvm-ar aarch64-linux-android-ar ar
            PATHS "${ANDROID_TOOLCHAIN_ROOT}/bin" NO_DEFAULT_PATH)
    find_program(_ffmpeg_ar NAMES llvm-ar ar)
    find_program(_ffmpeg_ranlib NAMES llvm-ranlib aarch64-linux-android-ranlib ranlib
            PATHS "${ANDROID_TOOLCHAIN_ROOT}/bin" NO_DEFAULT_PATH)
    find_program(_ffmpeg_ranlib NAMES llvm-ranlib ranlib)
    find_program(_ffmpeg_nm NAMES llvm-nm aarch64-linux-android-nm nm
            PATHS "${ANDROID_TOOLCHAIN_ROOT}/bin" NO_DEFAULT_PATH)
    find_program(_ffmpeg_nm NAMES llvm-nm nm)
    find_program(_ffmpeg_strip NAMES llvm-strip aarch64-linux-android-strip strip
            PATHS "${ANDROID_TOOLCHAIN_ROOT}/bin" NO_DEFAULT_PATH)
    find_program(_ffmpeg_strip NAMES llvm-strip strip)

    find_package(Threads REQUIRED)
    ProcessorCount(FFMPEG_BUILD_JOBS)
    if(NOT FFMPEG_BUILD_JOBS)
        set(FFMPEG_BUILD_JOBS 1)
    endif()

    set(FFMPEG_PREFIX "${CMAKE_BINARY_DIR}/ffmpeg-android-${ANDROID_ABI}")
    set(FFMPEG_INCLUDE_DIR "${FFMPEG_PREFIX}/include")
    file(MAKE_DIRECTORY "${FFMPEG_INCLUDE_DIR}")
    ExternalProject_Add(ffmpeg_build
            SOURCE_DIR "${ffmpeg_SOURCE_DIR}"
            CONFIGURE_COMMAND ${BASH_EXECUTABLE} <SOURCE_DIR>/configure
                --prefix=${FFMPEG_PREFIX}
                --enable-cross-compile
                --target-os=android
                --arch=${_ffmpeg_arch}
                --cc=${CMAKE_C_COMPILER}
                --cxx=${CMAKE_CXX_COMPILER}
                --as=${CMAKE_C_COMPILER}
                --ar=${_ffmpeg_ar}
                --ranlib=${_ffmpeg_ranlib}
                --nm=${_ffmpeg_nm}
                --strip=${_ffmpeg_strip}
                --extra-cflags=${_ffmpeg_cflags}
                --extra-ldflags=${_ffmpeg_ldflags}
                --disable-shared --enable-static --enable-pic
                --disable-programs --disable-doc --disable-debug
                --disable-autodetect --disable-vulkan ${_ffmpeg_asm_opt}
                --disable-everything
                --disable-avdevice --disable-avformat --disable-avfilter
                --disable-swresample
                --enable-avcodec --enable-avutil --enable-swscale
                --enable-decoder=mpeg2video --enable-parser=mpegvideo
            BUILD_COMMAND ${MAKE_EXECUTABLE} -j${FFMPEG_BUILD_JOBS}
            INSTALL_COMMAND ${MAKE_EXECUTABLE} install
            BUILD_BYPRODUCTS
                "${FFMPEG_PREFIX}/lib/libavcodec.a"
                "${FFMPEG_PREFIX}/lib/libavutil.a"
                "${FFMPEG_PREFIX}/lib/libswscale.a")

    foreach(ffmpeg_lib IN LISTS MIOPAN_FFMPEG_LIBS)
        add_library(${ffmpeg_lib} STATIC IMPORTED)
        set_target_properties(${ffmpeg_lib} PROPERTIES
                IMPORTED_LOCATION "${FFMPEG_PREFIX}/lib/lib${ffmpeg_lib}.a"
                INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
                INTERFACE_LINK_LIBRARIES "Threads::Threads;m;${CMAKE_DL_LIBS}")
        add_dependencies(${ffmpeg_lib} ffmpeg_build)
    endforeach()
    set_property(TARGET avcodec swscale APPEND PROPERTY INTERFACE_LINK_LIBRARIES avutil)
    set(MIOPAN_HAVE_FFMPEG ON)
    message(STATUS "FFmpeg Android (${ANDROID_ABI}): cross-compiling static MPEG-2 decoder.")
    return()
endif()'''
    i0 = t.find("if(ANDROID)")
    i1 = t.find("if(NOT WIN32)")
    if i0 < 0 or i1 < 0 or i1 <= i0:
        raise RuntimeError("Could not locate if(ANDROID) block in ffmpeg.cmake")
    return t[:i0] + ANDROID_FFMPEG_BLOCK + "\n\n" + t[i1:]
edit_file(ffmpeg_cmake, patch_ffmpeg_cmake)

# ---------------------------------------------------------------------------
# 3. miopan_android_paths.cpp (Strip trailing '/' + writability fallback)
# ---------------------------------------------------------------------------
apaths = pick("miopan_android_paths.cpp")
def patch_apaths(t):
    if "IsDirectoryWritable" in t:
        return t
    if "#include <SDL3/SDL_iostream.h>" not in t:
        t = replace_once(
            t,
            "#include <SDL3/SDL_filesystem.h>\n",
            "#include <SDL3/SDL_filesystem.h>\n#include <SDL3/SDL_iostream.h>\n",
            "apaths_inc",
        )
    t = replace_once(
        t,
        "bool EnsureDirectory(const std::string &path)\n{\n"
        "    if (path.empty())\n    {\n        return false;\n    }\n"
        "    std::error_code ec;\n"
        "    const std::filesystem::path fs_path = std::filesystem::u8path(path);\n"
        "    if (std::filesystem::is_directory(fs_path, ec))\n    {\n        return true;\n    }\n"
        "    ec.clear();\n"
        "    std::filesystem::create_directories(fs_path, ec);\n"
        "    if (ec)\n    {\n"
        '        SDL_Log("MioPan storage: failed to create %s: %s",\n'
        "                path.c_str(), ec.message().c_str());\n"
        "        return false;\n    }\n  return true;\n}",
        "bool EnsureDirectory(const std::string &path)\n{\n"
        "    if (path.empty()) return false;\n"
        "    std::string clean = path;\n"
        "    while (clean.size() > 1 && clean.back() == '/') clean.pop_back();\n"
        "    std::error_code ec;\n"
        "    const std::filesystem::path fs_path = std::filesystem::u8path(clean);\n"
        "    if (std::filesystem::is_directory(fs_path, ec)) return true;\n"
        "    ec.clear();\n"
        "    std::filesystem::create_directories(fs_path, ec);\n"
        "    if (ec)\n    {\n"
        '        SDL_Log("MioPan storage: failed to create %s: %s",\n'
        "                clean.c_str(), ec.message().c_str());\n"
        "        return false;\n    }\n"
        "    return std::filesystem::is_directory(fs_path, ec);\n}\n\n"
        "bool IsDirectoryWritable(const std::string &dir_with_slash)\n{\n"
        "    if (!EnsureDirectory(dir_with_slash)) return false;\n"
        '    const std::string probe = dir_with_slash + ".miopan_write_probe";\n'
        '    SDL_IOStream *io = SDL_IOFromFile(probe.c_str(), "wb");\n'
        "    if (io == nullptr)\n    {\n"
        '        SDL_Log("MioPan storage: %s not writable (%s)", dir_with_slash.c_str(), SDL_GetError());\n'
        "        return false;\n    }\n"
        "    const char ok = '1'; SDL_WriteIO(io, &ok, 1); SDL_CloseIO(io);\n"
        "    std::error_code ec;\n"
        "    std::filesystem::remove(std::filesystem::u8path(probe), ec);\n"
        "    return true;\n}",
        "apaths_ensure",
    )
    t = replace_once(
        t,
        '    const char *env = SDL_getenv("MIOPAN_USER_DIR");\n'
        '    if (env != nullptr && env[0] != \'\\0\')\n    {\n'
        '        std::string dir = NormalizeDir(env);\n'
        '        EnsureDirectory(dir);\n'
        '        SDL_Log("MioPan storage: root = %s (from MIOPAN_USER_DIR)", dir.c_str());\n'
        '        return dir;\n    }',
        '    const char *env = SDL_getenv("MIOPAN_USER_DIR");\n'
        '    if (env != nullptr && env[0] != \'\\0\')\n    {\n'
        '        std::string dir = NormalizeDir(env);\n'
        '        if (IsDirectoryWritable(dir))\n        {\n'
        '            SDL_Log("MioPan storage: root = %s (from MIOPAN_USER_DIR)", dir.c_str());\n'
        '            return dir;\n        }\n'
        '        SDL_Log("MioPan storage: MIOPAN_USER_DIR (%s) not writable; falling back", dir.c_str());\n    }',
        "apaths_env_probe",
    )
    t = replace_once(
        t,
        "    const char *ext_path = SDL_GetAndroidExternalStoragePath();\n"
        "    if (ext_path != nullptr && ext_path[0] != '\\0')\n    {\n"
        "        std::string dir = NormalizeDir(ext_path);\n"
        "        if (EnsureDirectory(dir))",
        "    const char *ext_path = SDL_GetAndroidExternalStoragePath();\n"
        "    if (ext_path != nullptr && ext_path[0] != '\\0')\n    {\n"
        "        std::string dir = NormalizeDir(ext_path);\n"
        "        if (IsDirectoryWritable(dir))",
        "apaths_ext_probe",
    )
    return t
edit_file(apaths, patch_apaths)

# ---------------------------------------------------------------------------
# 4. libmc.cpp (Use MioPan_StorageSavesDir on Android + real mkdir check)
# ---------------------------------------------------------------------------
libmc = pick("libmc.cpp")
def patch_libmc(t):
    if "MioPan_StorageSavesDir" in t:
        return t
    t = replace_once(
        t,
        '#include "../miopan/save/miopan_save_paths.h"\n',
        '#include "../miopan/save/miopan_save_paths.h"\n'
        '#include "../miopan/io/miopan_android_paths.h"\n',
        "libmc_inc",
    )
    t = replace_once(
        t,
        'std::filesystem::path CardRoot(int port, int slot)\n{\n'
        '    char leaf[64];\n'
        '    char path[1024];\n\n'
        '    std::snprintf(leaf, sizeof(leaf), "memcard/mc%d-%d", port, slot);\n\n'
        '    if (MioPan_PathPrepareUser(leaf, path, sizeof(path)) == 0)\n'
        '    {\n'
        '        return std::filesystem::path(".") / leaf;\n'
        '    }\n\n'
        '    return std::filesystem::u8path(path);\n}',
        'std::filesystem::path CardRoot(int port, int slot)\n{\n'
        '    char leaf[64];\n'
        '    char path[1024];\n'
        '    if (MioPan_StorageIsAndroid() != 0)\n'
        '    {\n'
        '        std::snprintf(leaf, sizeof(leaf), "mc%d-%d", port, slot);\n'
        '        if (MioPan_StorageJoin(MioPan_StorageSavesDir(), leaf, path, sizeof(path)) != 0)\n'
        '        {\n'
        '            return std::filesystem::u8path(path);\n'
        '        }\n'
        '    }\n'
        '    std::snprintf(leaf, sizeof(leaf), "memcard/mc%d-%d", port, slot);\n'
        '    if (MioPan_PathPrepareUser(leaf, path, sizeof(path)) != 0)\n'
        '    {\n'
        '        return std::filesystem::u8path(path);\n'
        '    }\n'
        '    std::snprintf(leaf, sizeof(leaf), "mc%d-%d", port, slot);\n'
        '    if (MioPan_StorageJoin(MioPan_StorageSavesDir(), leaf, path, sizeof(path)) != 0)\n'
        '    {\n'
        '        return std::filesystem::u8path(path);\n'
        '    }\n'
        '    return std::filesystem::path(".") / "memcard" / leaf;\n}',
        "libmc_cardroot",
    )
    t = replace_once(
        t,
        '    root = CardRoot(port, slot);\n'
        '    std::filesystem::create_directories(root, ec);\n\n'
        '    used = UsedClusters(root);',
        '    root = CardRoot(port, slot);\n'
        '    std::filesystem::create_directories(root, ec);\n'
        '    if (!std::filesystem::is_directory(root, ec))\n'
        '    {\n'
        '        return PostResult(sceMcResDeniedPermit);\n'
        '    }\n\n'
        '    used = UsedClusters(root);',
        "libmc_getinfo",
    )
    return t
edit_file(libmc, patch_libmc)

# ---------------------------------------------------------------------------
# 5. miopan_texture_override.h & .cpp (Cache generation invalidation)
# ---------------------------------------------------------------------------
tex_h = pick("miopan_texture_override.h")
def patch_tex_h(t):
    if "MioPan_TexOverrideGetCacheGeneration" in t:
        return t
    return replace_once(
        t,
        "void MioPan_TexOverrideReloadCustomIndex(void);",
        "void MioPan_TexOverrideReloadCustomIndex(void);\n"
        "uint64_t MioPan_TexOverrideGetCacheGeneration(void);",
        "tex_h_decl",
    )
edit_file(tex_h, patch_tex_h)

tex_cpp = pick("miopan_texture_override.cpp")
def patch_tex_cpp(t):
    if "MioPan_TexOverrideGetCacheGeneration" in t:
        return t
    t = replace_once(
        t,
        "std::atomic<uint64_t> g_overridden_count{0};",
        "std::atomic<uint64_t> g_overridden_count{0};\n"
        "std::atomic<uint64_t> g_cache_generation{1};",
        "tex_gen_var",
    )
    t = replace_once(
        t,
        "void MioPan_TexOverrideReloadCustomIndex(void)\n{\n"
        "    std::lock_guard<std::mutex> lock(g_mutex);\n"
        "    RebuildCustomIndexLocked();\n}",
        "void MioPan_TexOverrideReloadCustomIndex(void)\n{\n"
        "    {\n"
        "        std::lock_guard<std::mutex> lock(g_mutex);\n"
        "        RebuildCustomIndexLocked();\n"
        "    }\n"
        "    g_cache_generation.fetch_add(1, std::memory_order_release);\n}",
        "tex_reload_gen",
    )
    t = replace_once(
        t,
        "void MioPan_TexOverrideSetDumpEnabled(int enabled)\n{\n"
        "    g_dump_enabled.store(enabled != 0, std::memory_order_release);\n}",
        "void MioPan_TexOverrideSetDumpEnabled(int enabled)\n{\n"
        "    const bool want = enabled != 0;\n"
        "    const bool prev = g_dump_enabled.exchange(want, std::memory_order_acq_rel);\n"
        "    if (want && !prev)\n"
        "    {\n"
        "        g_cache_generation.fetch_add(1, std::memory_order_release);\n"
        "    }\n}",
        "tex_dump_gen",
    )
    t = replace_once(
        t,
        "        g_existing_dump_checked.clear();\n"
        "        }\n}",
        "        g_existing_dump_checked.clear();\n"
        "        if (g_dump_enabled.load(std::memory_order_acquire))\n"
        "        {\n"
        "            g_cache_generation.fetch_add(1, std::memory_order_release);\n"
        "        }\n"
        "    }\n}",
        "tex_session_gen",
    )
    t = replace_once(
        t,
        "size_t MioPan_TexOverrideGetCustomIndexCount(void)",
        "uint64_t MioPan_TexOverrideGetCacheGeneration(void)\n{\n"
        "    return g_cache_generation.load(std::memory_order_acquire);\n}\n\n"
        "size_t MioPan_TexOverrideGetCustomIndexCount(void)",
        "tex_get_gen",
    )
    return t
edit_file(tex_cpp, patch_tex_cpp)

# ---------------------------------------------------------------------------
# 6. miopan_ue5_pipeline.cpp (SSILVB 2-sampler, neutral Remake color defaults)
# ---------------------------------------------------------------------------
ue5_cpp = pick("miopan_ue5_pipeline.cpp")
def patch_ue5_cpp(t):
    new_defaults = (
        "void LoadDefaultSettings()\n{\n"
        "    MioPan_Ue5Settings &s = g_ue5.cfg;\n"
        "    s.enable_sky_dome = 0;\n"
        "    s.enable_puddle_ssr = 1;\n"
        "    s.enable_gtao_lite = 1;\n"
        "    s.enable_god_rays = 0;\n"
        "    s.enable_bloom = 1;\n"
        "    s.enable_katana_grade = 1;\n"
        "    s.time_sec = 0.0f;\n"
        "    s.water_height_y = 0.0f;\n"
        "    s.wetness_strength = 0.62f;\n"
        "    s.planar_weight = 1.0f;\n"
        "    s.ssr_steps = 0.0f;\n"
        "    s.fog_density = 0.0072f;\n"
        "    s.fog_height_falloff = 0.62f;\n"
        "    s.fog_max_opacity = 0.80f;\n"
        "    s.fog_color[0] = 0.022f; s.fog_color[1] = 0.021f; s.fog_color[2] = 0.024f;\n"
        "    s.moon_dir[0] = 0.35f; s.moon_dir[1] = -0.62f; s.moon_dir[2] = 0.70f;\n"
        "    s.moon_color[0] = 0.90f; s.moon_color[1] = 0.88f; s.moon_color[2] = 0.84f;\n"
        "    s.moon_intensity = 0.82f;\n"
        "    s.cloud_coverage = 0.56f;\n"
        "    s.star_intensity = 0.45f;\n"
        "    s.ao_intensity = 0.62f;\n"
        "    s.bloom_intensity = 0.34f;\n"
        "    s.bloom_threshold = 0.66f;\n"
        "    s.god_ray_intensity = 0.28f;\n"
        "    s.exposure = 1.15f;\n"
        "    s.bleach_bypass = 0.24f;\n"
        "    s.saturation = 0.94f;\n"
        "    s.contrast = 1.08f;\n"
        "    s.film_grain = 0.010f;\n"
        "    s.barrel_distortion = 0.0f;\n"
        "    s.chroma_aberration = 0.0f;\n"
        "    s.vignette = 0.34f;\n"
        "    s.ghost_proximity = 0.0f;\n"
        "    s.y_down_world = 1;\n"
        "    s.reversed_z = 1;\n"
        "    s.rcas_sharpen = 0.65f;\n"
        "    s.selective_crimson = 0.85f;\n"
        "    s.shadow_cool_tint = 0.05f;\n"
        "    s.depth_clarity = 0.24f;\n}"
    )
    i0 = t.find("void LoadDefaultSettings()\n{")
    i1 = t.find("\n}\n", i0)
    if i0 >= 0 and i1 > i0:
        t = t[:i0] + new_defaults + t[i1 + 2:]

    t = t.replace(
        'LoadShader("miopan_gtao_lite.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);',
        'LoadShader("miopan_gtao_lite.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 1);',
    )
    old_gtao_pass = (
        "        const SDL_GPUTextureSamplerBinding bind{ctx->scene_depth, g_ue5.nearest_clamp};\n"
        "        RunFullscreenPass(cmd, g_ue5.ao_tex, g_ue5.pipe_gtao,\n"
        "                          &bind, 1, &au, sizeof(au));"
    )
    if old_gtao_pass in t:
        t = replace_once(
            t,
            old_gtao_pass,
            "        const SDL_GPUTextureSamplerBinding gtao_binds[2] = {\n"
            "            {ctx->scene_depth, g_ue5.nearest_clamp},\n"
            "            {working_color, g_ue5.linear_clamp},\n"
            "        };\n"
            "        RunFullscreenPass(cmd, g_ue5.ao_tex, g_ue5.pipe_gtao,\n"
            "                          gtao_binds, 2, &au, sizeof(au));",
            "ue5_ssilvb_binds",
        )
    t = t.replace("s.shadow_cool_tint = 0.35f;", "s.shadow_cool_tint = 0.05f;")
    t = t.replace(
        "s.fog_color[0] = 0.025f; s.fog_color[1] = 0.032f; s.fog_color[2] = 0.044f;",
        "s.fog_color[0] = 0.022f; s.fog_color[1] = 0.021f; s.fog_color[2] = 0.024f;",
    )
    return t
edit_file(ue5_cpp, patch_ue5_cpp)

# ---------------------------------------------------------------------------
# 7. miopan_renderer.cpp (Override cache invalidation, 2D HD UV fix,
#    FRAGMENT_ALL default on Android, 3D-only UE5 post-process split)
# ---------------------------------------------------------------------------
rend = pick("miopan_renderer.cpp")
def patch_rend(t):
    if "s_tex_override_gen" not in t:
        t = replace_once(
            t,
            "void ConsumeTextureInvalidations()\n{\n",
            "void InvalidateAllCachedTexturesForOverride()\n{\n"
            "    g_tex0_cache.clear();\n"
            "    for (auto it = g_texture_cache.begin(); it != g_texture_cache.end();)\n"
            "    {\n"
            "        if (it->first == kVideoTextureHash)\n"
            "        {\n"
            "            ++it;\n"
            "            continue;\n"
            "        }\n"
            "        if (it->second.texture != nullptr)\n"
            "        {\n"
            "            g_pending_texture_uploads.erase(\n"
            "                std::remove_if(g_pending_texture_uploads.begin(),\n"
            "                               g_pending_texture_uploads.end(),\n"
            "                               [&it](const PendingTextureUpload &p) {\n"
            "                                   return p.texture == it->second.texture;\n"
            "                               }),\n"
            "                g_pending_texture_uploads.end());\n"
            "            g_texture_opacity.erase(it->second.texture);\n"
            "            ReleaseFrameTexture(it->second.texture);\n"
            "        }\n"
            "        it = g_texture_cache.erase(it);\n"
            "        g_texture_invalidations++;\n"
            "    }\n"
            "    for (FontTextureEntry &font : g_font_textures)\n"
            "    {\n"
            "        font.valid = false;\n"
            "        font.texture = nullptr;\n"
            "    }\n"
            "    g_current_font_texture = nullptr;\n"
            "}\n\n"
            "void ConsumeTextureInvalidations()\n{\n"
            "    static uint64_t s_tex_override_gen = 0;\n"
            "    const uint64_t override_gen = MioPan_TexOverrideGetCacheGeneration();\n"
            "    if (s_tex_override_gen != override_gen)\n"
            "    {\n"
            "        s_tex_override_gen = override_gen;\n"
            "        InvalidateAllCachedTexturesForOverride();\n"
            "    }\n",
            "rend_tex_inval",
        )

    t = t.replace(
        "        uv_scale_w = (float)entry->width;\n        uv_scale_h = (float)entry->height;",
        "        uv_scale_w = tex0 != nullptr ? (float)(1 << tex0->TW) : (float)entry->width;\n"
        "        uv_scale_h = tex0 != nullptr ? (float)(1 << tex0->TH) : (float)entry->height;",
    )

    t = t.replace(
        "#ifdef __ANDROID__\nint g_lighting_mode = MIOPAN_LIGHTING_FRAGMENT;\n#else",
        "#ifdef __ANDROID__\nint g_lighting_mode = MIOPAN_LIGHTING_FRAGMENT_ALL;\n#else",
    )

    m_post = re.search(r"\n([ \t]*)MioPan_Ue5RenderPostPasses\(cmd, &ue5_ctx\);\n", t)
    if m_post and "ue5_split_draw" not in t:
        t = replace_once(
            t,
            "    const size_t capture_count = g_capture_points.size();\n"
            "    if (vertices_uploaded || colours_ready || animated_vertices_ready)",
            "    bool has_3d_world = false;\n"
            "    size_t ue5_split_draw = 0;\n"
            "    for (size_t i = 0; i < g_draws.size(); i++)\n"
            "    {\n"
            "        const DrawCommand &d = g_draws[i];\n"
            "        if (d.transform_mesh && !d.shadow_caster)\n"
            "        {\n"
            "            has_3d_world = true;\n"
            "        }\n"
            "        if ((d.transform_mesh || d.source != DRAW_SOURCE_GENERIC || d.depth_test) &&\n"
            "            !d.finder_mask)\n"
            "        {\n"
            "            ue5_split_draw = i + 1;\n"
            "        }\n"
            "    }\n"
            "    const bool run_ue5_post = has_3d_world && MioPan_VideoIsLive() == 0;\n"
            "    bool ue5_post_done = false;\n"
            "    const size_t capture_count = g_capture_points.size();\n"
            "    if (vertices_uploaded || colours_ready || animated_vertices_ready)",
            "rend_ue5_split_calc",
        )
        t = replace_once(
            t,
            "            size_t segment_end = g_draws.size();\n"
            "            if (next_point < capture_count)\n"
            "            {\n"
            "                segment_end = std::min(g_capture_points[next_point].draw_index,\n"
            "                                       g_draws.size());\n"
            "            }",
            "            size_t segment_end = g_draws.size();\n"
            "            if (!msaa_on && run_ue5_post && !ue5_post_done && ue5_split_draw < segment_end)\n"
            "            {\n"
            "                segment_end = ue5_split_draw;\n"
            "            }\n"
            "            if (next_point < capture_count)\n"
            "            {\n"
            "                segment_end = std::min(g_capture_points[next_point].draw_index,\n"
            "                                       segment_end);\n"
            "            }",
            "rend_ue5_seg_end",
        )
        t = replace_once(
            t,
            "            while (next_point < capture_count &&\n"
            "                   g_capture_points[next_point].draw_index <= segment_end)\n"
            "            {\n"
            "                RecordGsCapture(cmd, scene_texture, render_width, render_height,\n"
            "                                g_capture_points[next_point]);\n"
            "                next_point++;\n"
            "            }\n\n"
            "            if (segment_end >= g_draws.size() && next_point >= capture_count)",
            "            if (!msaa_on && run_ue5_post && !ue5_post_done && segment_end >= ue5_split_draw)\n"
            "            {\n"
            "                ue5_post_done = true;\n"
            "                MioPan_Ue5RenderPostPasses(cmd, &ue5_ctx);\n"
            "            }\n\n"
            "            while (next_point < capture_count &&\n"
            "                   g_capture_points[next_point].draw_index <= segment_end)\n"
            "            {\n"
            "                RecordGsCapture(cmd, scene_texture, render_width, render_height,\n"
            "                                g_capture_points[next_point]);\n"
            "                next_point++;\n"
            "            }\n\n"
            "            if (segment_end >= g_draws.size() && next_point >= capture_count)",
            "rend_ue5_post_insert",
        )
        t = re.sub(
            r"\n([ \t]*)MioPan_Ue5RenderPostPasses\(cmd, &ue5_ctx\);\n",
            "\n    if (run_ue5_post && !ue5_post_done)\n"
            "    {\n"
            "        MioPan_Ue5RenderPostPasses(cmd, &ue5_ctx);\n"
            "    }\n",
            t,
            count=1,
        )
    return t
edit_file(rend, patch_rend)

# ---------------------------------------------------------------------------
# 8. miopan_input.cpp (Touch left thumbstick menu navigation)
# ---------------------------------------------------------------------------
inp = pick("miopan_input.cpp")
def patch_inp(t):
    if "s_touch_stick_nav" not in t and "PushRmlBtnKey" in t:
        t = replace_once(
            t,
            "static float s_lstick_ox = 0.14f, s_lstick_oy = 0.78f;\n"
            "static void ClearTouchState(void)\n{\n"
            "    s_touch_buttons = 0;\n"
            "    memset(s_touch_sticks, 0, sizeof(s_touch_sticks));\n"
            "    memset(s_fingers, 0, sizeof(s_fingers));\n"
            "    s_lstick_active = 0;\n}",
            "static float s_lstick_ox = 0.14f, s_lstick_oy = 0.78f;\n"
            "static bool s_touch_stick_nav[4] = {false, false, false, false};\n"
            "static void ClearTouchState(void)\n{\n"
            "    s_touch_buttons = 0;\n"
            "    memset(s_touch_sticks, 0, sizeof(s_touch_sticks));\n"
            "    memset(s_fingers, 0, sizeof(s_fingers));\n"
            "    memset(s_touch_stick_nav, 0, sizeof(s_touch_stick_nav));\n"
            "    s_lstick_active = 0;\n}",
            "inp_stick_nav_var",
        )
        t = replace_once(
            t,
            "    if (s_menu_suppressed != 0)\n"
            "        for (int b = 0; b < 16; b++)\n"
            "            if (((mask ^ prev) & (1u << b)) != 0) PushRmlBtnKey(b, (mask & (1u << b)) != 0);",
            "    if (s_menu_suppressed != 0)\n"
            "    {\n"
            "        for (int b = 0; b < 16; b++)\n"
            "            if (((mask ^ prev) & (1u << b)) != 0) PushRmlBtnKey(b, (mask & (1u << b)) != 0);\n"
            "        const bool horiz = SDL_fabsf(st[0]) > SDL_fabsf(st[1]);\n"
            "        const float along = horiz ? st[0] : st[1];\n"
            "        for (int d = 0; d < 4; d++)\n"
            "        {\n"
            "            const bool on_axis = (d >= 2) == horiz;\n"
            "            const bool neg = (d == 0 || d == 2);\n"
            "            const bool toward = neg ? (along < -0.1f) : (along > 0.1f);\n"
            "            const float thr = s_touch_stick_nav[d] ? 0.30f : 0.55f;\n"
            "            const bool want = on_axis && toward && SDL_fabsf(along) > thr;\n"
            "            if (want != s_touch_stick_nav[d])\n"
            "            {\n"
            "                s_touch_stick_nav[d] = want;\n"
            "                PushRmlBtnKey(d, want);\n"
            "            }\n"
            "        }\n"
            "    }",
            "inp_stick_nav_push",
        )
        t = t.replace(
            "    if (x < 0.45f) return 1;",
            "    if (x < 0.45f && y > 0.22f) return 1;",
        )
    return t
edit_file(inp, patch_inp)

# ---------------------------------------------------------------------------
# 9. RmlUi Transparent Minimap + Chapter/Room Header + Crimson Lacquer Theme
# ---------------------------------------------------------------------------
minimap_rml = pick("minimap.rml")
def patch_minimap_rml(t):
    if 'id="room-label"' not in t:
        t = replace_once(
            t,
            '        <div id="edge"></div>\n    </div>',
            '        <div id="edge"></div>\n    </div>\n'
            '    <p id="chapter-label"></p>\n'
            '    <p id="room-label"></p>',
            "minimap_rml_label",
        )
    return t
edit_file(minimap_rml, patch_minimap_rml)

minimap_rcss = pick("minimap.rcss")
def patch_minimap_rcss(t):
    t = t.replace("background-color: #6d6047b0;", "background-color: #08030428;")
    t = t.replace("border: 1dp #6b5528;", "border: 0dp #00000000;")
    t = t.replace("    decorator: image(images/vignette.png);\n", "")
    if "#room-label" not in t:
        t += (
            "\n#chapter-label\n{\n"
            "    position: absolute;\n"
            "    right: 20dp;\n"
            "    top: 126dp;\n"
            "    font-size: 11dp;\n"
            "    text-align: right;\n"
            "    color: #e3c27a;\n"
            "    font-effect: glow(1dp 2dp 0dp 0dp #000000d8);\n"
            "}\n"
            "\n#room-label\n{\n"
            "    position: absolute;\n"
            "    right: 20dp;\n"
            "    top: 140dp;\n"
            "    font-size: 10.5dp;\n"
            "    font-style: italic;\n"
            "    text-align: right;\n"
            "    color: #e6dac8;\n"
            "    font-effect: glow(1dp 2dp 0dp 0dp #000000d8);\n"
            "}\n"
        )
    return t
edit_file(minimap_rcss, patch_minimap_rcss)

minimap_cpp = pick("miopan_rml_minimap.cpp")
def patch_minimap_cpp(t):
    if "miopan_game_text.h" not in t:
        t = replace_once(
            t,
            '#include "miopan_rml_sprite.h"\n',
            '#include "miopan_rml_sprite.h"\n'
            '#include "miopan_game_text.h"\n'
            '#include "miopan_rml_common.h"\n'
            '#include "../../common/variable.h"\n',
            "minimap_cpp_inc",
        )
        t = replace_once(
            t,
            "    Rml::Element *player = nullptr;\n",
            "    Rml::Element *player = nullptr;\n"
            "    Rml::Element *chapter_label = nullptr;\n"
            "    Rml::Element *room_label = nullptr;\n"
            "    std::string shown_chapter_name;\n"
            "    std::string shown_room_name;\n",
            "minimap_cpp_member",
        )
        t = replace_once(
            t,
            '    g_minimap.player = g_minimap.document->GetElementById("player");\n',
            '    g_minimap.player = g_minimap.document->GetElementById("player");\n'
            '    g_minimap.chapter_label = g_minimap.document->GetElementById("chapter-label");\n'
            '    g_minimap.room_label = g_minimap.document->GetElementById("room-label");\n',
            "minimap_cpp_bind",
        )
        t = replace_once(
            t,
            "    float x = 0.0f;\n    float y = 0.0f;\n    ChangeWorldPosToWinPos",
            "    if (g_minimap.chapter_label != nullptr)\n"
            "    {\n"
            "        const int ch = (int)ingame_wrk.mChapterNo;\n"
            "        const std::string cname = ((unsigned)ch < 11)\n"
            "            ? MioPanGameText::Message(3, ch)\n"
            "            : std::string();\n"
            "        if (cname != g_minimap.shown_chapter_name)\n"
            "        {\n"
            "            g_minimap.chapter_label->SetInnerRML(MioPanRmlCommon::Escape(cname));\n"
            "            g_minimap.shown_chapter_name = cname;\n"
            "        }\n"
            "    }\n"
            "    if (g_minimap.room_label != nullptr)\n"
            "    {\n"
            "        const std::string rname = (room >= 0 && room < 240)\n"
            "            ? MioPanGameText::Message(0x51, GetMapLabelToRoomLabel(room))\n"
            "            : std::string();\n"
            "        if (rname != g_minimap.shown_room_name)\n"
            "        {\n"
            "            g_minimap.room_label->SetInnerRML(MioPanRmlCommon::Escape(rname));\n"
            "            g_minimap.shown_room_name = rname;\n"
            "        }\n"
            "    }\n\n"
            "    float x = 0.0f;\n    float y = 0.0f;\n    ChangeWorldPosToWinPos",
            "minimap_cpp_room_text",
        )
    t = t.replace(
        "look.r = 0xf2;\n            look.g = 0x96;\n            look.b = 0x58;",
        "look.r = 0xf0;\n            look.g = 0x6c;\n            look.b = 0x42;",
    )
    t = t.replace(
        "look.r = look.g = look.b = 0;",
        "look.r = 0xd8;\n            look.g = 0xd0;\n            look.b = 0xc4;",
    )
    return t
edit_file(minimap_cpp, patch_minimap_cpp)

pause_rml = pick("pause.rml")
def patch_pause_rml(t):
    if 'id="pause-info"' not in t:
        t = replace_once(
            t,
            '    <div id="prompts" class="prompts"></div>',
            '    <div id="pause-info">\n'
            '        <p id="pause-chapter"></p>\n'
            '        <p id="pause-room"></p>\n'
            '        <p id="pause-time"></p>\n'
            '    </div>\n'
            '    <div id="prompts" class="prompts"></div>',
            "pause_rml_info",
        )
    return t
edit_file(pause_rml, patch_pause_rml)

pause_cpp = pick("miopan_rml_pause.cpp")
def patch_pause_cpp(t):
    if "miopan_game_text.h" not in t:
        t = replace_once(
            t,
            '#include "miopan_rmlui.h"\n',
            '#include "miopan_rmlui.h"\n'
            '#include "miopan_game_text.h"\n'
            '#include "../../common/variable.h"\n'
            '#include "../../ingame/menu/play_data.h"\n'
            '#include "../../ingame/menu/plyr_room_info.h"\n',
            "pause_cpp_inc",
        )
        t = replace_once(
            t,
            "    Rml::Element *prompts = nullptr;\n",
            "    Rml::Element *prompts = nullptr;\n"
            "    Rml::Element *pause_chapter = nullptr;\n"
            "    Rml::Element *pause_room = nullptr;\n"
            "    Rml::Element *pause_time = nullptr;\n",
            "pause_cpp_members",
        )
        t = replace_once(
            t,
            '    g_pause.prompts = g_pause.document->GetElementById("prompts");\n',
            '    g_pause.prompts = g_pause.document->GetElementById("prompts");\n'
            '    g_pause.pause_chapter = g_pause.document->GetElementById("pause-chapter");\n'
            '    g_pause.pause_room = g_pause.document->GetElementById("pause-room");\n'
            '    g_pause.pause_time = g_pause.document->GetElementById("pause-time");\n',
            "pause_cpp_bind",
        )
        t = replace_once(
            t,
            "    Select(ITEM_CONTINUE);\n    ShowDocument();\n",
            "    if (g_pause.pause_chapter != nullptr)\n"
            "    {\n"
            "        const int ch = (int)ingame_wrk.mChapterNo;\n"
            "        const std::string cname = ((unsigned)ch < 11)\n"
            "            ? MioPanGameText::Message(3, ch)\n"
            "            : std::string();\n"
            "        g_pause.pause_chapter->SetInnerRML(MioPanRmlCommon::Escape(cname));\n"
            "    }\n"
            "    if (g_pause.pause_room != nullptr)\n"
            "    {\n"
            "        const int room = GetPlyrRoomLabel();\n"
            "        const std::string rname = (room >= 0 && room < 240)\n"
            "            ? MioPanGameText::Message(0x51, GetMapLabelToRoomLabel(room))\n"
            "            : std::string();\n"
            "        g_pause.pause_room->SetInnerRML(MioPanRmlCommon::Escape(rname));\n"
            "    }\n"
            "    if (g_pause.pause_time != nullptr)\n"
            "    {\n"
            "        const TIME_INFO played = GetPlayTime();\n"
            "        char tbuf[48];\n"
            "        std::snprintf(tbuf, sizeof(tbuf), \"%03d:%02d:%02d\", played.hour, played.min, played.sec);\n"
            "        g_pause.pause_time->SetInnerRML(tbuf);\n"
            "    }\n"
            "    Select(ITEM_CONTINUE);\n    ShowDocument();\n",
            "pause_cpp_open_info",
        )
    return t
edit_file(pause_cpp, patch_pause_cpp)

pause_rcss = pick("pause.rcss")
def patch_pause_rcss(t):
    if "left: 50%;" in t:
        t = t.replace(
            "    left: 50%;\n    top: 112dp;\n    width: 260dp;\n    margin-left: -130dp;\n    text-align: center;",
            "    left: 44dp;\n    top: 96dp;\n    width: 220dp;\n    text-align: left;",
        )
        t = t.replace("margin: 0 auto 2dp auto;", "margin: 0 0 4dp 0;")
        t = t.replace(
            "    border-left-color: #00000000;\n"
            "    decorator: image(images/cursor_bar.png);\n"
            "    font-effect: glow(0dp 3dp 0dp 0dp #e8902e66);",
            "    border-left-color: #d42a3d;\n"
            "    color: #fff6e8;\n"
            "    decorator: image(images/cursor_glow.png);\n"
            "    font-effect: glow(0dp 4dp 0dp 0dp #d42a3d88);",
        )
    if "#pause-info" not in t:
        t += (
            "\n#pause-info\n{\n"
            "    position: absolute;\n"
            "    right: 28dp;\n"
            "    top: 24dp;\n"
            "    text-align: right;\n"
            "}\n"
            "#pause-chapter\n{\n"
            "    font-size: 16dp;\n"
            "    color: #e3c27a;\n"
            "    font-effect: glow(0dp 3dp 0dp 0dp #000000aa);\n"
            "}\n"
            "#pause-room\n{\n"
            "    margin-top: 2dp;\n"
            "    font-size: 13dp;\n"
            "    color: #f0e6d8;\n"
            "}\n"
            "#pause-time\n{\n"
            "    margin-top: 3dp;\n"
            "    font-size: 11dp;\n"
            "    letter-spacing: 1dp;\n"
            "    color: #a89b8c;\n"
            "}\n"
        )
    return t
edit_file(pause_rcss, patch_pause_rcss)

theme_rcss = pick("theme.rcss")
def patch_theme_rcss(t):
    t = t.replace("background-color: #080505b8;", "background-color: #0c0305cc;")
    t = t.replace("border-left-color: #e8902e;", "border-left-color: #d42a3d;")
    t = t.replace("border: 1dp #b8913e;", "border: 1dp #9a7032;")
    return t
edit_file(theme_rcss, patch_theme_rcss)

load_rcss = pick("load.rcss")
def patch_load_rcss(t):
    t = t.replace("border-color: #e2bc62;", "border-color: #d42a3d;")
    t = t.replace("background-color: #2a1a0ee0;", "background-color: #2c0b11e6;")
    t = t.replace("background-color: #0a0807d8;", "background-color: #100608e0;")
    return t
edit_file(load_rcss, patch_load_rcss)

print("SELESAI: p6_fixes.py")
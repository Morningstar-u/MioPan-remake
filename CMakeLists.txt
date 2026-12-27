# ==========================================================================
#  zero2np — PC & Android ARM64 port build
#
#  Fatal Frame II (Crimson Butterfly, Feb 6 2004 prototype) reconstruction,
#  retargeted from PS2 EE to host PC and native Android ARM64-v8a.
#
#  Desktop configure + build:
#     cmake -S . -B build
#     cmake --build build
#  Android ARM64-v8a configure + APK build:
#     cmake -S . -B build-android -G Ninja \
#       -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake \
#       -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 \
#       -DCMAKE_BUILD_TYPE=Release -DMIKUPAN_COMPILE_SHADERS=OFF
#     cmake --build build-android --target MioPan-apk
# ==========================================================================

cmake_minimum_required(VERSION 3.25)
project(MioPan LANGUAGES C CXX)

# The reconstructed .c files use a few post-C99 conveniences (e.g. `auto`);
# ask for the newest C the host compiler offers.  C++ files stay on C++20.
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(WIN32 AND NOT MSVC)
    set(CMAKE_EXE_LINKER_FLAGS "-static")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Releases are built in the Steam Runtime 3 SDK for its old glibc, but
    # with its gcc-14, whose libstdc++ is newer than the one sniper and older
    # distros carry.  Link the C++ runtime in.  glibc itself has to stay
    # dynamic: SDL dlopens the GPU drivers and windowing libraries through it.
    string(APPEND CMAKE_EXE_LINKER_FLAGS " -static-libstdc++ -static-libgcc")
endif()

if(ANDROID)
    set(MIOPAN_ANDROID_PAGE_SIZE "16384"
        CACHE STRING "Maximum Android ELF page size for native shared libraries.")
    set(MIOPAN_ANDROID_PAGE_SIZE_LINK_FLAGS
        "-Wl,-z,max-page-size=${MIOPAN_ANDROID_PAGE_SIZE}")
    foreach(linker_flag_var
            CMAKE_EXE_LINKER_FLAGS
            CMAKE_SHARED_LINKER_FLAGS
            CMAKE_MODULE_LINKER_FLAGS)
        string(APPEND ${linker_flag_var} " ${MIOPAN_ANDROID_PAGE_SIZE_LINK_FLAGS}")
    endforeach()
endif()

if(WIN32)
    set(APP_ICON_RESOURCE_WINDOWS "${CMAKE_CURRENT_SOURCE_DIR}/extern/icon.rc")
endif()

set(BUILD_SHARED_LIBS OFF)
list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/MioPan)

include(sdl3)
include(spdlog)
include(cglm)
include(imgui)
include(implot)
include(rmlui)
include(shadercross)
include(ffmpeg)
include(save_zlib)
include(stb)
include(cgltf)

# ---- sources ------------------------------------------------------------
file(GLOB_RECURSE MIOPAN_TRANSLATION_UNITS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/zero_rom/zero2np/src/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/zero_rom/zero2np/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/zero_rom/zero2np/src/*.cc"
)
file(GLOB_RECURSE MIOPAN_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/zero_rom/zero2np/src/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/zero_rom/zero2np/src/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/zero_rom/zero2np/src/*.inc"
)
set(MIOPAN_SOURCES ${MIOPAN_TRANSLATION_UNITS} ${MIOPAN_HEADERS})
set_source_files_properties(${MIOPAN_HEADERS} PROPERTIES HEADER_FILE_ONLY TRUE)

# ---- include search paths (every directory that holds a header) ---------
set(MIOPAN_INCLUDE_DIRS
    zero_rom/zero2np/src
    zero_rom/zero2np/src/sdk
    zero_rom/zero2np/src/main
    zero_rom/zero2np/src/common
    zero_rom/zero2np/src/outgame
    zero_rom/zero2np/src/debug
    zero_rom/zero2np/src/album/prg
    zero_rom/zero2np/src/save_load/prg
    zero_rom/zero2np/src/system/os
    zero_rom/zero2np/src/system/eeiop
    zero_rom/zero2np/src/system/iop
    zero_rom/zero2np/src/ingame/loading
    zero_rom/zero2np/src/ingame/menu
    zero_rom/zero2np/src/ingame/photo
    zero_rom/zero2np/src/graphics/graph2d
    zero_rom/zero2np/src/graphics/graph3d
    zero_rom/zero2np/src/graphics/graph3d/ctl
    zero_rom/zero2np/src/graphics/movie
)
# NOTE: src/graphics/graph3d/custom is deliberately NOT an include dir — its
# libstdc++-v2 port ships a `stdlib.h` that would shadow the host <stdlib.h>.
# The custom string code reaches those headers via "custom/..." relative paths.

# The reconstruction is effectively C++ (bare `enum` names used as types,
# `auto`, ...), so compile every translation unit — including the .c files —
# as C++ regardless of extension.
set_source_files_properties(${MIOPAN_TRANSLATION_UNITS} PROPERTIES LANGUAGE CXX)

if(ANDROID)
    add_library(MioPan SHARED ${MIOPAN_SOURCES})
    set_target_properties(MioPan PROPERTIES OUTPUT_NAME main)
else()
    add_executable(MioPan ${MIOPAN_SOURCES} ${APP_ICON_RESOURCE_WINDOWS})
    endif()
add_dependencies(MioPan compile_shaders)
target_include_directories(MioPan PRIVATE ${MIOPAN_INCLUDE_DIRS})
target_link_libraries(MioPan PRIVATE
    SDL3::SDL3
    spdlog::spdlog
    cglm
    imgui::imgui
    implot::implot
    RmlUi::RmlUi
    ZLIB::ZLIBSTATIC
    stb::stb
    cgltf::cgltf
)
if(ANDROID)
    target_link_libraries(MioPan PRIVATE log android m)
elseif(NOT MSVC AND NOT WIN32)
    target_link_libraries(MioPan PRIVATE m)
endif()

# The MPEG-2 decoder behind sceMpegGetPicture(); see cmake/ffmpeg.cmake.
if(MIOPAN_HAVE_FFMPEG)
    target_compile_definitions(MioPan PRIVATE MIOPAN_HAVE_FFMPEG=1)
    target_include_directories(MioPan PRIVATE "${FFMPEG_INCLUDE_DIR}")
    target_link_libraries(MioPan PRIVATE avcodec avutil swscale)
    if(WIN32)
        add_custom_command(TARGET MioPan POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${MIOPAN_FFMPEG_ROOT}/bin"
                    "$<TARGET_FILE_DIR:MioPan>"
        )
    endif()
endif()

if(NOT ANDROID)
    add_custom_command(TARGET MioPan POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_SOURCE_DIR}/resources"
                "$<TARGET_FILE_DIR:MioPan>/resources"
    )

    # Deploy RmlUi documents, style sheets and translations on every build.
    file(GLOB_RECURSE MIOPAN_RML_FILES CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/resources/rml/*"
        "${CMAKE_SOURCE_DIR}/resources/lang/*.po")
    set(MIOPAN_RML_DEPLOYED)
    foreach(rml_file ${MIOPAN_RML_FILES})
        file(RELATIVE_PATH rml_relative "${CMAKE_SOURCE_DIR}" "${rml_file}")
        set(rml_output "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${rml_relative}")
        get_filename_component(rml_output_dir "${rml_output}" DIRECTORY)
        add_custom_command(
            OUTPUT "${rml_output}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${rml_output_dir}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${rml_file}" "${rml_output}"
            DEPENDS "${rml_file}"
            VERBATIM
        )
        list(APPEND MIOPAN_RML_DEPLOYED "${rml_output}")
    endforeach()
    add_custom_target(deploy_rml DEPENDS ${MIOPAN_RML_DEPLOYED})
    add_dependencies(MioPan deploy_rml)

    # The UI's typeface, downloaded by cmake/rmlui.cmake.
    add_custom_command(TARGET MioPan POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "$<TARGET_FILE_DIR:MioPan>/resources/fonts"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${MIOPAN_RMLUI_FONT_FILES}
                "$<TARGET_FILE_DIR:MioPan>/resources/fonts"
    )
endif()

# ---- build stamp for the log banner -------------------------------------
set(MIOPAN_VERSION "dev" CACHE STRING "Release number, e.g. 1.0.0; \"dev\" for any other build.")
set(MIOPAN_BUILD_COMMIT "unknown")
find_package(Git QUIET)
if(GIT_FOUND AND EXISTS "${CMAKE_SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --short=12 HEAD
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        OUTPUT_VARIABLE MIOPAN_GIT_COMMIT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=no -- .
                ":(exclude)resources/shaders/dxil"
                ":(exclude)resources/shaders/msl"
                ":(exclude)resources/shaders/spirv"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        OUTPUT_VARIABLE MIOPAN_GIT_DIRTY
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(MIOPAN_GIT_COMMIT)
        set(MIOPAN_BUILD_COMMIT "${MIOPAN_GIT_COMMIT}")
        if(NOT MIOPAN_GIT_DIRTY STREQUAL "")
            string(APPEND MIOPAN_BUILD_COMMIT "-dirty")
        endif()
    endif()
endif()
message(STATUS "Build stamp: ${MIOPAN_VERSION} ${MIOPAN_BUILD_COMMIT}")

set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/zero_rom/zero2np/src/miopan/io/miopan_log.cpp"
    PROPERTIES COMPILE_DEFINITIONS
        "MIOPAN_VERSION=\"${MIOPAN_VERSION}\";MIOPAN_BUILD_COMMIT=\"${MIOPAN_BUILD_COMMIT}\";MIOPAN_BUILD_TYPE=\"${CMAKE_BUILD_TYPE}\""
)

# Force-include the EE base-type shim into every TU.
set(MIOPAN_PREFIX_HEADER
    "${CMAKE_CURRENT_SOURCE_DIR}/zero_rom/zero2np/src/sdk/pc_prefix.h")
if(MSVC)
    target_compile_options(MioPan PRIVATE "/FI${MIOPAN_PREFIX_HEADER}")
else()
    target_compile_options(MioPan PRIVATE -include "${MIOPAN_PREFIX_HEADER}")
endif()

# ---- aliasing ------------------------------------------------------------
# NOT OPTIONAL: SGDSELF32<T>::get(), sgdRemap(), DMA walks, and GetFileInPak()
# alias structs through u_int* in place. Keep -fno-strict-aliasing on every
# non-MSVC build type and fresh configure.
if(NOT MSVC)
    target_compile_options(MioPan PRIVATE -fno-strict-aliasing)
endif()

# ---- buffer-overflow checks in Debug -------------------------------------
# Guarded off on Android: Bionic NDK headers do not support _FORTIFY_SOURCE=3.
option(MIOPAN_DEBUG_FORTIFY
       "Build the GCC/Clang Debug config at -Og with _FORTIFY_SOURCE=3" ON)
if(NOT MSVC AND NOT ANDROID AND MIOPAN_DEBUG_FORTIFY)
    target_compile_options(MioPan PRIVATE $<$<CONFIG:Debug>:-Og>)
    target_compile_definitions(MioPan PRIVATE $<$<CONFIG:Debug>:_FORTIFY_SOURCE=3>)
endif()

# ---- host-compiler quirks ------------------------------------------------
if(MSVC)
    target_compile_options(MioPan PRIVATE
        /permissive
        /W1
        /wd4996
        /D_CRT_SECURE_NO_WARNINGS
        /Zc:preprocessor
    )
else()
    target_compile_options(MioPan PRIVATE -w -fpermissive)
endif()

# ---- Android APK packaging -----------------------------------------------
include(miopan_android)

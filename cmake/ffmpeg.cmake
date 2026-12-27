# FFmpeg -- the MPEG-2 video decoder behind sceMpegGetPicture().
#
# Only three libraries are needed:
#   avcodec   the decoder itself
#   avutil    its frame/buffer types
#   swscale   YUV420P -> RGBA, which is the format the IPU produced
#
# Windows uses extern/ffmpeg, Android optionally uses prebuilt ABI-grouped
# shared libs under extern/ffmpeg/android/<ABI>, and Linux/macOS build a
# static MPEG-2 decoder from source.

set(MIOPAN_FFMPEG_ROOT "${CMAKE_SOURCE_DIR}/extern/ffmpeg"
        CACHE PATH "Root of the prebuilt FFmpeg tree (include/, lib/, bin/).")

set(MIOPAN_FFMPEG_LIBS avcodec avutil swscale)
set(MIOPAN_HAVE_FFMPEG OFF)
set(MIOPAN_ANDROID_SHARED_LIB_TARGETS)

if(ANDROID)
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

    if(NOT FFMPEG_INCLUDE_DIR)
        message(STATUS
                "FFmpeg Android headers not found for ${ANDROID_ABI} -- "
                "building without a video decoder. Movies will play audio over black.")
        return()
    endif()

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
            message(FATAL_ERROR
                    "MIOPAN_ANDROID_FFMPEG_LIBRARY does not exist: "
                    "${MIOPAN_ANDROID_FFMPEG_LIBRARY}")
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
        message(STATUS
                "FFmpeg Android (merged): ${_single_so} -- video decoding enabled.")
        message(STATUS
                "Prebuilt Android FFmpeg must be linked with "
                "-Wl,-z,max-page-size=16384 for 16 KB page-size devices.")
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
    foreach(ffmpeg_lib IN LISTS MIOPAN_FFMPEG_LIBS)
        set(_found_so "")
        foreach(_lib_dir IN LISTS _android_lib_dirs)
            if(EXISTS "${_lib_dir}/lib${ffmpeg_lib}.so")
                set(_found_so "${_lib_dir}/lib${ffmpeg_lib}.so")
                break()
            endif()
        endforeach()
        if(NOT _found_so)
            message(STATUS
                    "FFmpeg Android library lib${ffmpeg_lib}.so not found for "
                    "${ANDROID_ABI} -- building without a video decoder.")
            return()
        endif()
        list(APPEND _split_sos "${_found_so}")
    endforeach()

    foreach(ffmpeg_lib _so_path IN ZIP_LISTS MIOPAN_FFMPEG_LIBS _split_sos)
        add_library(${ffmpeg_lib} SHARED IMPORTED)
        set_target_properties(${ffmpeg_lib} PROPERTIES
                IMPORTED_LOCATION "${_so_path}"
                INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
                INTERFACE_LINK_LIBRARIES "android;log")
    endforeach()
    set(MIOPAN_ANDROID_SHARED_LIB_TARGETS ${MIOPAN_FFMPEG_LIBS})
    set(MIOPAN_HAVE_FFMPEG ON)
    message(STATUS "FFmpeg Android (split) found for ${ANDROID_ABI} -- video decoding enabled.")
    return()
endif()

if(NOT WIN32)
    enable_language(C)
    include(FetchContent)
    include(ExternalProject)
    include(ProcessorCount)
    FetchContent_Declare(ffmpeg
            GIT_REPOSITORY https://github.com/FFmpeg/FFmpeg.git
            GIT_TAG n8.1
            GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(ffmpeg)

    find_program(BASH_EXECUTABLE bash REQUIRED)
    find_program(MAKE_EXECUTABLE make REQUIRED)
    find_package(Threads REQUIRED)
    ProcessorCount(FFMPEG_BUILD_JOBS)
    if(NOT FFMPEG_BUILD_JOBS)
        set(FFMPEG_BUILD_JOBS 1)
    endif()

    set(FFMPEG_PREFIX "${CMAKE_BINARY_DIR}/ffmpeg")
    set(FFMPEG_INCLUDE_DIR "${FFMPEG_PREFIX}/include")
    file(MAKE_DIRECTORY "${FFMPEG_INCLUDE_DIR}")
    ExternalProject_Add(ffmpeg_build
            SOURCE_DIR "${ffmpeg_SOURCE_DIR}"
            CONFIGURE_COMMAND ${BASH_EXECUTABLE} <SOURCE_DIR>/configure
                --prefix=${FFMPEG_PREFIX}
                --cc=${CMAKE_C_COMPILER}
                --disable-shared --enable-static --enable-pic
                --disable-programs --disable-doc --disable-debug
                --disable-autodetect --disable-x86asm --disable-everything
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
    message(STATUS "FFmpeg: building MPEG-2 decoder from source -- video decoding enabled.")
    return()
endif()

if(NOT EXISTS "${MIOPAN_FFMPEG_ROOT}/include/libavcodec/avcodec.h")
    message(STATUS
            "FFmpeg not found at ${MIOPAN_FFMPEG_ROOT} -- building without a "
            "video decoder.  Movies will play their audio over a black screen.")
    return()
endif()

set(FFMPEG_INCLUDE_DIR "${MIOPAN_FFMPEG_ROOT}/include")

function(_miopan_ffmpeg_implib out_var lib)
    set(candidates)
    if(WIN32)
        if(MSVC)
            list(APPEND candidates
                    "${MIOPAN_FFMPEG_ROOT}/lib/${lib}.lib"
                    "${MIOPAN_FFMPEG_ROOT}/lib/lib${lib}.dll.a")
        else()
            list(APPEND candidates
                    "${MIOPAN_FFMPEG_ROOT}/lib/lib${lib}.dll.a"
                    "${MIOPAN_FFMPEG_ROOT}/lib/${lib}.lib")
        endif()
    else()
        list(APPEND candidates
                "${MIOPAN_FFMPEG_ROOT}/lib/lib${lib}.so"
                "${MIOPAN_FFMPEG_ROOT}/lib/lib${lib}.a")
    endif()

    foreach(candidate IN LISTS candidates)
        if(EXISTS "${candidate}")
            set(${out_var} "${candidate}" PARENT_SCOPE)
            return()
        endif()
    endforeach()

    set(${out_var} "" PARENT_SCOPE)
endfunction()

foreach(ffmpeg_lib IN LISTS MIOPAN_FFMPEG_LIBS)
    _miopan_ffmpeg_implib(ffmpeg_implib "${ffmpeg_lib}")
    if(NOT ffmpeg_implib)
        message(STATUS
                "FFmpeg tree at ${MIOPAN_FFMPEG_ROOT} has headers but no import "
                "library for ${ffmpeg_lib} -- building without a video decoder.")
        return()
    endif()

    add_library(${ffmpeg_lib} SHARED IMPORTED)
    if(WIN32)
        set_target_properties(${ffmpeg_lib} PROPERTIES
                IMPORTED_IMPLIB "${ffmpeg_implib}"
                INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}")
    else()
        set_target_properties(${ffmpeg_lib} PROPERTIES
                IMPORTED_LOCATION "${ffmpeg_implib}"
                INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}")
    endif()
endforeach()

set(MIOPAN_HAVE_FFMPEG ON)
message(STATUS "FFmpeg found at ${MIOPAN_FFMPEG_ROOT} -- video decoding enabled.")

if(NOT ANDROID)
    return()
endif()

option(MIOPAN_ANDROID_APK
        "Create a debug-signed Android APK target named MioPan-apk."
        ON)

set(MIOPAN_ANDROID_PACKAGE "io.github.mikompilation.miopan"
        CACHE STRING "Android application package name.")
set(MIOPAN_ANDROID_LABEL "MioPan"
        CACHE STRING "Android launcher label.")
set(MIOPAN_ANDROID_VERSION_CODE "1"
        CACHE STRING "Android application versionCode.")
set(MIOPAN_ANDROID_VERSION_NAME "0.1"
        CACHE STRING "Android application versionName.")
set(MIOPAN_ANDROID_MIN_SDK "24"
        CACHE STRING "Android minimum SDK version.")
set(MIOPAN_ANDROID_TARGET_SDK "35"
        CACHE STRING "Android target SDK version.")
set(MIOPAN_ANDROID_ICON_SOURCE
        "${CMAKE_SOURCE_DIR}/resources/miopan.png"
        CACHE FILEPATH "Launcher icon PNG packaged as @drawable/miopan.")

if(NOT MIOPAN_ANDROID_APK)
    return()
endif()

if(NOT sdl3_SOURCE_DIR)
    message(FATAL_ERROR
            "MIOPAN_ANDROID_APK requires SDL3 to be provided by cmake/sdl3.cmake.")
endif()

if(NOT TARGET SDL3::SDL3-shared)
    message(FATAL_ERROR
            "MIOPAN_ANDROID_APK requires the shared SDL3 Android library.")
endif()

list(APPEND CMAKE_MODULE_PATH "${sdl3_SOURCE_DIR}/cmake/android")

if(NOT SDL_ANDROID_HOME)
    if(DEFINED ENV{ANDROID_HOME})
        set(SDL_ANDROID_HOME "$ENV{ANDROID_HOME}")
    elseif(DEFINED ENV{ANDROID_SDK_ROOT})
        set(SDL_ANDROID_HOME "$ENV{ANDROID_SDK_ROOT}")
    endif()
endif()
file(TO_CMAKE_PATH "${SDL_ANDROID_HOME}" SDL_ANDROID_HOME)

if(NOT SDL_ANDROID_HOME OR NOT IS_DIRECTORY "${SDL_ANDROID_HOME}")
    message(FATAL_ERROR
            "Android APK packaging requires SDL_ANDROID_HOME or ANDROID_HOME.")
endif()

if(NOT SDL_ANDROID_BUILD_TOOLS_ROOT
        OR NOT IS_DIRECTORY "${SDL_ANDROID_BUILD_TOOLS_ROOT}")
    file(GLOB MIOPAN_ANDROID_BUILD_TOOL_DIRS
            LIST_DIRECTORIES TRUE
            "${SDL_ANDROID_HOME}/build-tools/*")
    if(NOT MIOPAN_ANDROID_BUILD_TOOL_DIRS)
        message(FATAL_ERROR
                "No Android build-tools found under ${SDL_ANDROID_HOME}/build-tools.")
    endif()
    list(SORT MIOPAN_ANDROID_BUILD_TOOL_DIRS
            COMPARE NATURAL
            ORDER DESCENDING)
    list(GET MIOPAN_ANDROID_BUILD_TOOL_DIRS 0 SDL_ANDROID_BUILD_TOOLS_ROOT)
endif()

if(NOT SDL_ANDROID_PLATFORM_ANDROID_JAR
        OR NOT EXISTS "${SDL_ANDROID_PLATFORM_ANDROID_JAR}")
    set(MIOPAN_ANDROID_PLATFORM_JAR
            "${SDL_ANDROID_HOME}/platforms/android-${MIOPAN_ANDROID_TARGET_SDK}/android.jar")
    if(EXISTS "${MIOPAN_ANDROID_PLATFORM_JAR}")
        set(SDL_ANDROID_PLATFORM_ANDROID_JAR "${MIOPAN_ANDROID_PLATFORM_JAR}")
    else()
        file(GLOB MIOPAN_ANDROID_PLATFORM_JARS
                "${SDL_ANDROID_HOME}/platforms/android-*/android.jar")
        if(NOT MIOPAN_ANDROID_PLATFORM_JARS)
            message(FATAL_ERROR
                    "No Android platform android.jar found under ${SDL_ANDROID_HOME}/platforms.")
        endif()
        list(SORT MIOPAN_ANDROID_PLATFORM_JARS
                COMPARE NATURAL
                ORDER DESCENDING)
        list(GET MIOPAN_ANDROID_PLATFORM_JARS 0 SDL_ANDROID_PLATFORM_ANDROID_JAR)
    endif()
endif()

foreach(tool_var AAPT2_BIN APKSIGNER_BIN D8_BIN ZIPALIGN_BIN
                 Java_JAVAC_EXECUTABLE Java_JAR_EXECUTABLE
                 KEYTOOL_BIN ZIP_BIN ADB_BIN)
    if(DEFINED ${tool_var} AND ${tool_var} AND NOT EXISTS "${${tool_var}}")
        unset(${tool_var} CACHE)
        unset(${tool_var})
    endif()
endforeach()

foreach(java_tool_var Java_JAVAC_EXECUTABLE Java_JAR_EXECUTABLE KEYTOOL_BIN)
    if(DEFINED ${java_tool_var} AND ${java_tool_var})
        file(TO_CMAKE_PATH "${${java_tool_var}}" MIOPAN_ANDROID_JAVA_TOOL_PATH)
        string(FIND "${MIOPAN_ANDROID_JAVA_TOOL_PATH}"
                "Common Files/Oracle/Java/javapath"
                MIOPAN_ANDROID_JAVA_SHIM_POS)
        if(NOT MIOPAN_ANDROID_JAVA_SHIM_POS EQUAL -1)
            unset(${java_tool_var} CACHE)
            unset(${java_tool_var})
        endif()
    endif()
endforeach()

find_program(AAPT2_BIN NAMES aapt2 aapt2.exe
        PATHS "${SDL_ANDROID_BUILD_TOOLS_ROOT}" NO_DEFAULT_PATH)
find_program(APKSIGNER_BIN NAMES apksigner apksigner.bat
        PATHS "${SDL_ANDROID_BUILD_TOOLS_ROOT}" NO_DEFAULT_PATH)
find_program(D8_BIN NAMES d8 d8.bat
PATHS "${SDL_ANDROID_BUILD_TOOLS_ROOT}" NO_DEFAULT_PATH)
find_program(ZIPALIGN_BIN NAMES zipalign zipalign.exe
        PATHS "${SDL_ANDROID_BUILD_TOOLS_ROOT}" NO_DEFAULT_PATH)
find_program(ADB_BIN NAMES adb adb.exe
        PATHS "${SDL_ANDROID_HOME}/platform-tools" NO_DEFAULT_PATH)

find_program(Java_JAVAC_EXECUTABLE NAMES javac javac.exe
        PATHS
            "C:/Program Files/Android/Android Studio/jbr/bin"
            "$ENV{JAVA_HOME}/bin"
        NO_DEFAULT_PATH)
find_program(Java_JAVAC_EXECUTABLE NAMES javac javac.exe)
find_program(Java_JAR_EXECUTABLE NAMES jar jar.exe
        PATHS
            "C:/Program Files/Android/Android Studio/jbr/bin"
            "$ENV{JAVA_HOME}/bin"
        NO_DEFAULT_PATH)
find_program(Java_JAR_EXECUTABLE NAMES jar jar.exe)
find_program(KEYTOOL_BIN NAMES keytool keytool.exe
        PATHS
            "C:/Program Files/Android/Android Studio/jbr/bin"
            "$ENV{JAVA_HOME}/bin"
        NO_DEFAULT_PATH)
find_program(KEYTOOL_BIN NAMES keytool keytool.exe)
find_program(ZIP_BIN NAMES zip zip.exe
        PATHS
            "C:/msys64/usr/bin"
            "C:/cygwin64/bin"
            "C:/Program Files/Git/usr/bin"
        NO_DEFAULT_PATH)
find_program(ZIP_BIN NAMES zip zip.exe)

foreach(tool AAPT2_BIN APKSIGNER_BIN D8_BIN ZIPALIGN_BIN
             Java_JAVAC_EXECUTABLE Java_JAR_EXECUTABLE KEYTOOL_BIN ZIP_BIN)
    if(NOT ${tool} OR NOT EXISTS "${${tool}}")
        message(FATAL_ERROR "Required Android packaging tool not found: ${tool}")
    endif()
endforeach()

function(miopan_import_android_tool target path)
    if(NOT TARGET ${target})
        add_executable(${target} IMPORTED)
        set_property(TARGET ${target} PROPERTY IMPORTED_LOCATION "${path}")
    endif()
endfunction()

miopan_import_android_tool(SdlAndroid::aapt2 "${AAPT2_BIN}")
miopan_import_android_tool(SdlAndroid::apksigner "${APKSIGNER_BIN}")
miopan_import_android_tool(SdlAndroid::d8 "${D8_BIN}")
miopan_import_android_tool(SdlAndroid::zipalign "${ZIPALIGN_BIN}")
miopan_import_android_tool(SdlAndroid::keytool "${KEYTOOL_BIN}")
miopan_import_android_tool(SdlAndroid::zip "${ZIP_BIN}")
if(ADB_BIN)
    miopan_import_android_tool(SdlAndroid::adb "${ADB_BIN}")
endif()

include(SdlAndroidFunctions)
set(MIOPAN_ANDROID_GENERATED_DIR "${CMAKE_BINARY_DIR}/android")
set(MIOPAN_ANDROID_INTERMEDIATES_DIR "${CMAKE_BINARY_DIR}/intermediates")
set(MIOPAN_ANDROID_APK_WORK_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/MioPan-unaligned-apk.dir")
file(MAKE_DIRECTORY
        "${MIOPAN_ANDROID_GENERATED_DIR}"
        "${MIOPAN_ANDROID_INTERMEDIATES_DIR}"
        "${MIOPAN_ANDROID_APK_WORK_DIR}")

set(MIOPAN_ANDROID_MANIFEST
        "${MIOPAN_ANDROID_GENERATED_DIR}/AndroidManifest.xml")
configure_file(
        "${CMAKE_SOURCE_DIR}/android/AndroidManifest.xml.in"
        "${MIOPAN_ANDROID_MANIFEST}"
        @ONLY)

# Use MIOPAN_ANDROID_ICON_SOURCE if present, otherwise fall back to
# resources/rml/images/butterfly.png so CI builds succeed cleanly.
set(_miopan_icon_input "${MIOPAN_ANDROID_ICON_SOURCE}")
if(NOT EXISTS "${_miopan_icon_input}")
    set(_miopan_icon_input "${CMAKE_SOURCE_DIR}/resources/rml/images/butterfly.png")
endif()

set(MIOPAN_ANDROID_ICON_RESOURCE
        "${MIOPAN_ANDROID_GENERATED_DIR}/res/drawable/miopan.png")
set(MIOPAN_ANDROID_ICON_FLAT
        "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/MioPan-apk-res.dir/drawable_miopan.png.flat")
set(MIOPAN_ANDROID_ICON_AAPT2_INPUT "android/res/drawable/miopan.png")
if(CMAKE_HOST_WIN32)
    string(REPLACE "/" "\\" MIOPAN_ANDROID_ICON_AAPT2_INPUT
            "${MIOPAN_ANDROID_ICON_AAPT2_INPUT}")
endif()
add_custom_command(
        OUTPUT "${MIOPAN_ANDROID_ICON_RESOURCE}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory
                "${MIOPAN_ANDROID_GENERATED_DIR}/res/drawable"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${_miopan_icon_input}"
                "${MIOPAN_ANDROID_ICON_RESOURCE}"
        DEPENDS "${_miopan_icon_input}"
        VERBATIM)
add_custom_command(
        OUTPUT "${MIOPAN_ANDROID_ICON_FLAT}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory
                "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/MioPan-apk-res.dir"
        COMMAND SdlAndroid::aapt2 compile
                -o "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/MioPan-apk-res.dir"
                "${MIOPAN_ANDROID_ICON_AAPT2_INPUT}"
        DEPENDS "${MIOPAN_ANDROID_ICON_RESOURCE}"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
        VERBATIM)
add_custom_target(MioPan-apk-res
        DEPENDS "${MIOPAN_ANDROID_ICON_FLAT}")
set_property(TARGET MioPan-apk-res PROPERTY OUTPUTS
        "${MIOPAN_ANDROID_ICON_FLAT}")
set_property(TARGET MioPan-apk-res PROPERTY SOURCES
        "${MIOPAN_ANDROID_ICON_RESOURCE}")
        if(TARGET SDL3::Jar)
    set(MIOPAN_ANDROID_SDL_JAR "$<TARGET_PROPERTY:SDL3::Jar,JAR_FILE>")
    set(MIOPAN_ANDROID_SDL_JAR_DEPENDS "${MIOPAN_ANDROID_SDL_JAR}")
else()
    set(MIOPAN_ANDROID_SDL_JAVA_ROOT
            "${sdl3_SOURCE_DIR}/android-project/app/src/main/java")
    file(GLOB MIOPAN_ANDROID_SDL_JAVA_SOURCES
            "${MIOPAN_ANDROID_SDL_JAVA_ROOT}/org/libsdl/app/*.java")
    set(MIOPAN_ANDROID_SDL_JAVA_CLASSES
            "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/MioPan-SDL3-jar.dir/classes")
    set(MIOPAN_ANDROID_SDL_JAR
            "${CMAKE_BINARY_DIR}/android/SDL3.jar")

    add_custom_command(
            OUTPUT "${MIOPAN_ANDROID_SDL_JAR}"
            COMMAND "${CMAKE_COMMAND}" -E remove_directory
                    "${MIOPAN_ANDROID_SDL_JAVA_CLASSES}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "${MIOPAN_ANDROID_SDL_JAVA_CLASSES}"
            COMMAND "${Java_JAVAC_EXECUTABLE}"
                    -source 1.8
                    -target 1.8
                    -encoding utf-8
                    -bootclasspath "${SDL_ANDROID_PLATFORM_ANDROID_JAR}"
                    -cp "${SDL_ANDROID_PLATFORM_ANDROID_JAR}"
                    -d "${MIOPAN_ANDROID_SDL_JAVA_CLASSES}"
                    ${MIOPAN_ANDROID_SDL_JAVA_SOURCES}
            COMMAND "${Java_JAR_EXECUTABLE}" cf
                    "${MIOPAN_ANDROID_SDL_JAR}"
                    -C "${MIOPAN_ANDROID_SDL_JAVA_CLASSES}" .
            DEPENDS ${MIOPAN_ANDROID_SDL_JAVA_SOURCES}
            VERBATIM)
    add_custom_target(MioPan-SDL3-jar
            DEPENDS "${MIOPAN_ANDROID_SDL_JAR}")
    set(MIOPAN_ANDROID_SDL_JAR_DEPENDS MioPan-SDL3-jar)
endif()

set(MIOPAN_ANDROID_DEBUG_KEYSTORE
        "${CMAKE_BINARY_DIR}/MioPan-debug-keystore_debug.keystore")
add_custom_command(
        OUTPUT "${MIOPAN_ANDROID_DEBUG_KEYSTORE}"
        COMMAND "${CMAKE_COMMAND}" -E rm -f
                "${MIOPAN_ANDROID_DEBUG_KEYSTORE}"
        COMMAND "${KEYTOOL_BIN}" -genkeypair
                -keystore "${MIOPAN_ANDROID_DEBUG_KEYSTORE}"
                -storepass android
                -alias androiddebugkey
                -keypass android
                -keyalg RSA
                -keysize 2048
                -validity 10000
                -dname "C=US, O=Android, CN=Android Debug"
                -noprompt
        VERBATIM)
add_custom_target(MioPan-debug-keystore
        DEPENDS "${MIOPAN_ANDROID_DEBUG_KEYSTORE}")
set_property(TARGET MioPan-debug-keystore PROPERTY OUTPUT
        "${MIOPAN_ANDROID_DEBUG_KEYSTORE}")
        sdl_android_link_resources(MioPan-apk-linked
        MANIFEST "${MIOPAN_ANDROID_MANIFEST}"
        PACKAGE "${MIOPAN_ANDROID_PACKAGE}"
        MIN_SDK_VERSION "${MIOPAN_ANDROID_MIN_SDK}"
        TARGET_SDK_VERSION "${MIOPAN_ANDROID_TARGET_SDK}"
        RES_TARGETS MioPan-apk-res
)

set(MIOPAN_ANDROID_DEX_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/MioPan-dex.dir")
set(MIOPAN_ANDROID_CLASSES_DEX
        "${MIOPAN_ANDROID_DEX_DIR}/classes.dex")
file(MAKE_DIRECTORY "${MIOPAN_ANDROID_DEX_DIR}")

add_custom_command(
        OUTPUT "${MIOPAN_ANDROID_CLASSES_DEX}"
        COMMAND "${CMAKE_COMMAND}" -E remove_directory
                "${MIOPAN_ANDROID_DEX_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory
                "${MIOPAN_ANDROID_DEX_DIR}"
        COMMAND "${D8_BIN}"
                "${MIOPAN_ANDROID_SDL_JAR}"
                --lib "${SDL_ANDROID_PLATFORM_ANDROID_JAR}"
                --output "${MIOPAN_ANDROID_DEX_DIR}"
        DEPENDS ${MIOPAN_ANDROID_SDL_JAR_DEPENDS}
        VERBATIM)
add_custom_target(MioPan-dex DEPENDS "${MIOPAN_ANDROID_CLASSES_DEX}")
set_property(TARGET MioPan-dex PROPERTY OUTPUT
        "${MIOPAN_ANDROID_CLASSES_DEX}")

set(MIOPAN_ANDROID_UNALIGNED_APK
        "${MIOPAN_ANDROID_INTERMEDIATES_DIR}/MioPan-unaligned.apk")

set(MIOPAN_ANDROID_STL_TYPE "${ANDROID_STL}")
if(NOT MIOPAN_ANDROID_STL_TYPE)
    set(MIOPAN_ANDROID_STL_TYPE "${CMAKE_ANDROID_STL_TYPE}")
endif()

set(MIOPAN_ANDROID_NEEDS_LIBCXX_SHARED FALSE)
if(MIOPAN_ANDROID_STL_TYPE STREQUAL "c++_shared")
    set(MIOPAN_ANDROID_NEEDS_LIBCXX_SHARED TRUE)
endif()

if(NOT MIOPAN_ANDROID_NEEDS_LIBCXX_SHARED)
    if(CMAKE_READELF AND EXISTS "${CMAKE_READELF}")
        set(MIOPAN_ANDROID_READELF "${CMAKE_READELF}")
    else()
        find_program(MIOPAN_ANDROID_READELF_BIN
                NAMES llvm-readelf llvm-readelf.exe
                PATHS "${ANDROID_TOOLCHAIN_ROOT}/bin"
                NO_DEFAULT_PATH)
        find_program(MIOPAN_ANDROID_READELF_BIN
                NAMES llvm-readelf llvm-readelf.exe)
        set(MIOPAN_ANDROID_READELF "${MIOPAN_ANDROID_READELF_BIN}")
    endif()

    set(MIOPAN_ANDROID_PREBUILT_LIBS)
    foreach(prebuilt_lib_target IN LISTS MIOPAN_ANDROID_SHARED_LIB_TARGETS)
        if(TARGET ${prebuilt_lib_target})
            get_target_property(prebuilt_lib_is_imported
                    ${prebuilt_lib_target} IMPORTED)
            get_target_property(prebuilt_lib_location
                    ${prebuilt_lib_target} IMPORTED_LOCATION)
            if(prebuilt_lib_is_imported
                    AND prebuilt_lib_location
                    AND EXISTS "${prebuilt_lib_location}")
                list(APPEND MIOPAN_ANDROID_PREBUILT_LIBS
                        "${prebuilt_lib_location}")
            endif()
        endif()
    endforeach()
    list(REMOVE_DUPLICATES MIOPAN_ANDROID_PREBUILT_LIBS)

    foreach(prebuilt_lib IN LISTS MIOPAN_ANDROID_PREBUILT_LIBS)
        if(MIOPAN_ANDROID_READELF)
            execute_process(
                    COMMAND "${MIOPAN_ANDROID_READELF}" -d "${prebuilt_lib}"
                    OUTPUT_VARIABLE MIOPAN_ANDROID_READELF_OUT
                    ERROR_QUIET)
            if(MIOPAN_ANDROID_READELF_OUT MATCHES "libc\\+\\+_shared\\.so")
                set(MIOPAN_ANDROID_NEEDS_LIBCXX_SHARED TRUE)
                break()
            endif()
        else()
            set(MIOPAN_ANDROID_NEEDS_LIBCXX_SHARED TRUE)
            break()
        endif()
    endforeach()
endif()

set(MIOPAN_ANDROID_LIBCXX_SHARED "")
if(MIOPAN_ANDROID_NEEDS_LIBCXX_SHARED)
    if(ANDROID_ABI STREQUAL "arm64-v8a")
        set(MIOPAN_ANDROID_LIBCXX_TRIPLE "aarch64-linux-android")
    elseif(ANDROID_ABI STREQUAL "armeabi-v7a")
        set(MIOPAN_ANDROID_LIBCXX_TRIPLE "arm-linux-androideabi")
    elseif(ANDROID_ABI STREQUAL "x86_64")
        set(MIOPAN_ANDROID_LIBCXX_TRIPLE "x86_64-linux-android")
    elseif(ANDROID_ABI STREQUAL "x86")
        set(MIOPAN_ANDROID_LIBCXX_TRIPLE "i686-linux-android")
    elseif(ANDROID_ABI STREQUAL "riscv64")
        set(MIOPAN_ANDROID_LIBCXX_TRIPLE "riscv64-linux-android")
    else()
        set(MIOPAN_ANDROID_LIBCXX_TRIPLE "${CMAKE_ANDROID_ARCH_TRIPLE}")
    endif()

    foreach(libcxx_candidate
            "${CMAKE_SYSROOT}/usr/lib/${MIOPAN_ANDROID_LIBCXX_TRIPLE}/libc++_shared.so"
            "${ANDROID_TOOLCHAIN_ROOT}/sysroot/usr/lib/${MIOPAN_ANDROID_LIBCXX_TRIPLE}/libc++_shared.so"
            "${ANDROID_NDK}/toolchains/llvm/prebuilt/${ANDROID_HOST_TAG}/sysroot/usr/lib/${MIOPAN_ANDROID_LIBCXX_TRIPLE}/libc++_shared.so"
            "${CMAKE_ANDROID_NDK}/toolchains/llvm/prebuilt/${ANDROID_HOST_TAG}/sysroot/usr/lib/${MIOPAN_ANDROID_LIBCXX_TRIPLE}/libc++_shared.so")
        if(libcxx_candidate AND EXISTS "${libcxx_candidate}")
            set(MIOPAN_ANDROID_LIBCXX_SHARED "${libcxx_candidate}")
            break()
        endif()
        endforeach()

    if(NOT MIOPAN_ANDROID_LIBCXX_SHARED)
        file(GLOB_RECURSE MIOPAN_ANDROID_LIBCXX_GLOB
                "${ANDROID_NDK}/toolchains/llvm/prebuilt/*/sysroot/usr/lib/${MIOPAN_ANDROID_LIBCXX_TRIPLE}/libc++_shared.so"
                "${CMAKE_ANDROID_NDK}/toolchains/llvm/prebuilt/*/sysroot/usr/lib/${MIOPAN_ANDROID_LIBCXX_TRIPLE}/libc++_shared.so")
        if(MIOPAN_ANDROID_LIBCXX_GLOB)
            list(GET MIOPAN_ANDROID_LIBCXX_GLOB 0 MIOPAN_ANDROID_LIBCXX_SHARED)
        endif()
    endif()

    if(NOT MIOPAN_ANDROID_LIBCXX_SHARED)
        message(FATAL_ERROR
                "A packaged library needs libc++_shared.so but it was not found "
                "for ${ANDROID_ABI} (triple ${MIOPAN_ANDROID_LIBCXX_TRIPLE}).")
    endif()

    message(STATUS
            "Bundling Android C++ runtime into APK: "
            "${MIOPAN_ANDROID_LIBCXX_SHARED}")
endif()

set(MIOPAN_ANDROID_EXTRA_LIB_COMMANDS)
set(MIOPAN_ANDROID_EXTRA_LIB_DEPENDS)
foreach(android_shared_lib IN LISTS MIOPAN_ANDROID_SHARED_LIB_TARGETS)
    list(APPEND MIOPAN_ANDROID_EXTRA_LIB_COMMANDS
            COMMAND "${CMAKE_COMMAND}" -E copy
                    "$<TARGET_FILE:${android_shared_lib}>"
                    "lib/${ANDROID_ABI}/$<TARGET_FILE_NAME:${android_shared_lib}>"
            COMMAND "${ZIP_BIN}" -u -q
                    "${MIOPAN_ANDROID_UNALIGNED_APK}"
                    "lib/${ANDROID_ABI}/$<TARGET_FILE_NAME:${android_shared_lib}>")
    list(APPEND MIOPAN_ANDROID_EXTRA_LIB_DEPENDS "${android_shared_lib}")
endforeach()

if(MIOPAN_ANDROID_LIBCXX_SHARED)
    list(APPEND MIOPAN_ANDROID_EXTRA_LIB_COMMANDS
            COMMAND "${CMAKE_COMMAND}" -E copy
                    "${MIOPAN_ANDROID_LIBCXX_SHARED}"
                    "lib/${ANDROID_ABI}/libc++_shared.so"
            COMMAND "${ZIP_BIN}" -u -q
                    "${MIOPAN_ANDROID_UNALIGNED_APK}"
                    "lib/${ANDROID_ABI}/libc++_shared.so")
endif()

# Copy MioPan's downloaded Crimson Text UI fonts into assets/resources/fonts/
# so RmlUi renders text correctly on Android devices.
set(MIOPAN_ANDROID_FONT_COMMANDS)
if(MIOPAN_RMLUI_FONT_FILES)
    list(APPEND MIOPAN_ANDROID_FONT_COMMANDS
            COMMAND "${CMAKE_COMMAND}" -E make_directory "assets/resources/fonts"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    ${MIOPAN_RMLUI_FONT_FILES}
                    "assets/resources/fonts")
endif()
add_custom_command(
        OUTPUT "${MIOPAN_ANDROID_UNALIGNED_APK}"
        COMMAND "${CMAKE_COMMAND}" -E remove_directory "lib"
        COMMAND "${CMAKE_COMMAND}" -E remove_directory "assets"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "lib/${ANDROID_ABI}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "assets"
        COMMAND "${CMAKE_COMMAND}" -E copy
                "$<TARGET_PROPERTY:MioPan-apk-linked,OUTPUT>"
                "${MIOPAN_ANDROID_UNALIGNED_APK}"
        COMMAND "${CMAKE_COMMAND}" -E copy
                "$<TARGET_PROPERTY:MioPan-dex,OUTPUT>"
                "classes.dex"
        COMMAND "${ZIP_BIN}" -u -q -j
                "${MIOPAN_ANDROID_UNALIGNED_APK}"
                "classes.dex"
        COMMAND "${CMAKE_COMMAND}" -E copy
                "$<TARGET_FILE:SDL3::SDL3-shared>"
                "lib/${ANDROID_ABI}/$<TARGET_FILE_NAME:SDL3::SDL3-shared>"
        COMMAND "${ZIP_BIN}" -u -q
                "${MIOPAN_ANDROID_UNALIGNED_APK}"
                "lib/${ANDROID_ABI}/$<TARGET_FILE_NAME:SDL3::SDL3-shared>"
        COMMAND "${CMAKE_COMMAND}" -E copy
                "$<TARGET_FILE:MioPan>"
                "lib/${ANDROID_ABI}/$<TARGET_FILE_NAME:MioPan>"
        COMMAND "${ZIP_BIN}" -u -q
                "${MIOPAN_ANDROID_UNALIGNED_APK}"
                "lib/${ANDROID_ABI}/$<TARGET_FILE_NAME:MioPan>"
        ${MIOPAN_ANDROID_EXTRA_LIB_COMMANDS}
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${CMAKE_SOURCE_DIR}/resources"
                "assets/resources"
        ${MIOPAN_ANDROID_FONT_COMMANDS}
        COMMAND "${ZIP_BIN}" -u -r -q
                "${MIOPAN_ANDROID_UNALIGNED_APK}"
                "assets"
        DEPENDS
                MioPan-apk-linked
                MioPan-dex
                MioPan
                SDL3::SDL3-shared
                ${MIOPAN_ANDROID_EXTRA_LIB_DEPENDS}
                compile_shaders
        WORKING_DIRECTORY "${MIOPAN_ANDROID_APK_WORK_DIR}"
        VERBATIM)
add_custom_target(MioPan-unaligned-apk
        DEPENDS "${MIOPAN_ANDROID_UNALIGNED_APK}")
set_property(TARGET MioPan-unaligned-apk PROPERTY OUTPUT
        "${MIOPAN_ANDROID_UNALIGNED_APK}")

sdl_apk_align(MioPan-aligned-apk MioPan-unaligned-apk
        OUTDIR "${MIOPAN_ANDROID_INTERMEDIATES_DIR}")
sdl_apk_sign(MioPan-apk MioPan-aligned-apk
        KEYSTORE MioPan-debug-keystore
        OUTPUT "${CMAKE_BINARY_DIR}/MioPan.apk")

if(TARGET SdlAndroid::adb)
    add_custom_target(install-MioPan
            COMMAND "${CMAKE_COMMAND}" -DACTION=install
                    "-DAPKS=$<TARGET_PROPERTY:MioPan-apk,OUTPUT>"
                    -P "${sdl3_SOURCE_DIR}/cmake/android/SdlAndroidScript.cmake"
            DEPENDS MioPan-apk
            VERBATIM)
    add_custom_target(start-MioPan
            COMMAND "$<TARGET_FILE:SdlAndroid::adb>" shell am start-activity -S
                    "${MIOPAN_ANDROID_PACKAGE}/org.libsdl.app.SDLActivity"
            VERBATIM)
    add_custom_target(uninstall-MioPan
            COMMAND "$<TARGET_FILE:SdlAndroid::adb>" uninstall
                    "${MIOPAN_ANDROID_PACKAGE}"
            VERBATIM)
endif()


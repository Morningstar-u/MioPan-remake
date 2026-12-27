include(FetchContent)

# Single-header glTF 2.0 / .glb loader for modern character head and hair
# mesh injection (miopan_glb_head_inject.cpp).
FetchContent_Declare(
    cgltf_src
    GIT_REPOSITORY https://github.com/jkuhlmann/cgltf.git
    GIT_TAG        v1.15
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  cmake-do-not-configure
)

FetchContent_MakeAvailable(cgltf_src)

add_library(cgltf INTERFACE)
add_library(cgltf::cgltf ALIAS cgltf)
target_include_directories(cgltf INTERFACE "${cgltf_src_SOURCE_DIR}")

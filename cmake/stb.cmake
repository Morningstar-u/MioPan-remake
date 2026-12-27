include(FetchContent)

# Single-header PNG decoder/encoder for live texture dumping and unlimited
# 32-bit RGBA PNG texture overrides (miopan_texture_override.cpp).
FetchContent_Declare(
    stb_src
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        2c980bb59875b0d32144a71867fbdebb2f77cd20
    SOURCE_SUBDIR  cmake-do-not-configure
)

FetchContent_MakeAvailable(stb_src)

add_library(stb INTERFACE)
add_library(stb::stb ALIAS stb)
target_include_directories(stb INTERFACE "${stb_src_SOURCE_DIR}")

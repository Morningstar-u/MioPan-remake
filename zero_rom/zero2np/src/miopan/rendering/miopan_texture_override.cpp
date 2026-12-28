#include "miopan_texture_override.h"

#include "../io/miopan_android_paths.h"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <imgui.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include <stb_image.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{

constexpr uint64_t kFnvOffset = 14695981039346656037ull;
constexpr uint64_t kFnvPrime  = 1099511628211ull;

std::mutex g_mutex;
bool g_initialized = false;
std::atomic<bool> g_dump_enabled{false};
char g_session_buf[128] = "act1";
std::string g_session_str = "act1";

std::unordered_map<uint64_t, std::string> g_custom_index;
std::unordered_set<uint64_t> g_dumped_hashes;
std::unordered_set<uint64_t> g_existing_dump_checked;
std::atomic<uint64_t> g_dumped_count{0};
std::atomic<uint64_t> g_overridden_count{0};
uint64_t HashMix(uint64_t hash, const void *data, size_t size)
{
    const auto *bytes = static_cast<const unsigned char *>(data);
    for (size_t i = 0; i < size; ++i)
    {
        hash ^= bytes[i];
        hash *= kFnvPrime;
    }
    return hash;
}

std::string FormatHashHex(uint64_t hash)
{
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx",
                  static_cast<unsigned long long>(hash));
    return std::string(buf);
}

bool ParseHashStem(const std::string &stem, uint64_t *out_hash)
{
    if (stem.size() != 16 || out_hash == nullptr)
    {
        return false;
    }
    uint64_t value = 0;
    for (char ch : stem)
    {
        value <<= 4;
        if (ch >= '0' && ch <= '9')
        {
            value |= static_cast<uint64_t>(ch - '0');
        }
        else if (ch >= 'a' && ch <= 'f')
        {
            value |= static_cast<uint64_t>(ch - 'a' + 10);
        }
        else if (ch >= 'A' && ch <= 'F')
        {
            value |= static_cast<uint64_t>(ch - 'A' + 10);
        }
        else
        {
            return false;
        }
    }
    *out_hash = value;
    return true;
}

bool IsPngPath(const std::filesystem::path &path)
{
    const auto ext_u8 = path.extension().u8string();
    const std::string ext(reinterpret_cast<const char *>(ext_u8.data()),
                          ext_u8.size());
    return ext.size() == 4 && SDL_strcasecmp(ext.c_str(), ".png") == 0;
}
bool FileExistsUtf8(const std::string &path)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(std::filesystem::u8path(path), ec);
}

void RebuildCustomIndexLocked()
{
    g_custom_index.clear();
    MioPan_StorageEnsureLayout();
    const std::string root = MioPan_StorageTexturesCustomDir();
    std::error_code ec;
    const std::filesystem::path root_path = std::filesystem::u8path(root);
    if (!std::filesystem::is_directory(root_path, ec))
    {
        return;
    }
    std::filesystem::recursive_directory_iterator it(
        root_path,
        std::filesystem::directory_options::skip_permission_denied,
        ec);
    const std::filesystem::recursive_directory_iterator end;
    for (; !ec && it != end; it.increment(ec))
    {
        if (!it->is_regular_file(ec))
        {
            continue;
        }
        const std::filesystem::path &entry_path = it->path();
        if (!IsPngPath(entry_path))
        {
            continue;
        }
        const auto stem_u8 = entry_path.stem().u8string();
        const std::string stem(reinterpret_cast<const char *>(stem_u8.data()),
                               stem_u8.size());
        uint64_t hash = 0;
        if (!ParseHashStem(stem, &hash))
        {
            continue;
        }
        const auto full_u8 = entry_path.u8string();
        const std::string full(reinterpret_cast<const char *>(full_u8.data()),
                               full_u8.size());
        g_custom_index[hash] = full;
    }
    SDL_Log("MioPan tex-override: indexed %zu custom PNG override(s) in %s",
            g_custom_index.size(), root.c_str());
}

void StbWriteToVector(void *context, void *data, int size)
{
    if (context == nullptr || data == nullptr || size <= 0)
    {
        return;
    }
    auto *out = static_cast<std::vector<unsigned char> *>(context);
    const auto *src = static_cast<const unsigned char *>(data);
    out->insert(out->end(), src, src + size);
}
bool WritePngUtf8(const std::string &path,
                  const unsigned char *rgba,
                  int width,
                  int height)
{
    std::vector<unsigned char> encoded;
    encoded.reserve(static_cast<size_t>(width) * static_cast<size_t>(height) * 2u);
    const int ok = stbi_write_png_to_func(StbWriteToVector,
                                          &encoded,
                                          width,
                                          height,
                                          4,
                                          rgba,
                                          width * 4);
    if (ok == 0 || encoded.empty())
    {
        SDL_Log("MioPan tex-override: PNG encode failed for %s", path.c_str());
        return false;
    }
    if (!SDL_SaveFile(path.c_str(), encoded.data(), encoded.size()))
    {
        SDL_Log("MioPan tex-override: failed writing %s: %s",
                path.c_str(), SDL_GetError());
        return false;
    }
    return true;
}

unsigned char *DecodePngUtf8(const std::string &path, int *out_w, int *out_h)
{
    size_t file_size = 0;
    void *raw = SDL_LoadFile(path.c_str(), &file_size);
    if (raw == nullptr || file_size == 0)
    {
        if (raw != nullptr)
        {
            SDL_free(raw);
        }
        return nullptr;
    }
    int w = 0;
    int h = 0;
    int channels = 0;
    unsigned char *rgba = stbi_load_from_memory(
        static_cast<const stbi_uc *>(raw),
        static_cast<int>(file_size),
        &w,
        &h,
        &channels,
        4);
    SDL_free(raw);
    if (rgba == nullptr || w <= 0 || h <= 0)
    {
        if (rgba != nullptr)
        {
            stbi_image_free(rgba);
        }
        SDL_Log("MioPan tex-override: decode failed for %s", path.c_str());
        return nullptr;
    }
    *out_w = w;
    *out_h = h;
    return rgba;
}

} // namespace
extern "C" {

void MioPan_TexOverrideInit(void)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_initialized)
    {
        return;
    }
    MioPan_StorageEnsureLayout();
    RebuildCustomIndexLocked();
    g_initialized = true;
}

void MioPan_TexOverrideShutdown(void)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_custom_index.clear();
    g_dumped_hashes.clear();
    g_existing_dump_checked.clear();
    g_initialized = false;
}

void MioPan_TexOverrideReloadCustomIndex(void)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    RebuildCustomIndexLocked();
}

void MioPan_TexOverrideSetDumpEnabled(int enabled)
{
    g_dump_enabled.store(enabled != 0, std::memory_order_release);
}

int MioPan_TexOverrideGetDumpEnabled(void)
{
    return g_dump_enabled.load(std::memory_order_acquire) ? 1 : 0;
}

void MioPan_TexOverrideSetDumpSession(const char *session)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    const std::string next = (session != nullptr && session[0] != '\0')
                                 ? std::string(session)
                                 : std::string("act1");
    if (next != g_session_str)
    {
        g_session_str = next;
        std::snprintf(g_session_buf, sizeof(g_session_buf), "%s",
                      g_session_str.c_str());
        g_existing_dump_checked.clear();
    }
}

const char *MioPan_TexOverrideGetDumpSession(void)
{
    return g_session_buf;
}
uint64_t MioPan_TexOverrideGetDumpedCount(void)
{
    return g_dumped_count.load(std::memory_order_acquire);
}

uint64_t MioPan_TexOverrideGetOverriddenCount(void)
{
    return g_overridden_count.load(std::memory_order_acquire);
}

size_t MioPan_TexOverrideGetCustomIndexCount(void)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_custom_index.size();
}

uint64_t MioPan_TexOverrideHashRgba(const unsigned char *rgba,
                                    int width,
                                    int height)
{
    if (rgba == nullptr || width <= 0 || height <= 0)
    {
        return 0;
    }
    uint64_t hash = kFnvOffset;
    hash = HashMix(hash, &width, sizeof(width));
    hash = HashMix(hash, &height, sizeof(height));
    const size_t bytes =
        static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    return HashMix(hash, rgba, bytes);
}

uint64_t MioPan_TexOverrideHashPixelClut(const unsigned char *pixels,
                                         size_t pixel_bytes,
                                         const unsigned char *clut,
                                         size_t clut_bytes,
                                         int width,
                                         int height)
{
    uint64_t hash = kFnvOffset;
    hash = HashMix(hash, &width, sizeof(width));
    hash = HashMix(hash, &height, sizeof(height));
    if (pixels != nullptr && pixel_bytes > 0)
    {
        hash = HashMix(hash, pixels, pixel_bytes);
    }
    if (clut != nullptr && clut_bytes > 0)
    {
        hash = HashMix(hash, clut, clut_bytes);
    }
    return hash;
}

void MioPan_TexOverrideFreeBuffer(unsigned char *buffer)
{
    if (buffer != nullptr)
    {
        stbi_image_free(buffer);
    }
}
int MioPan_TexOverrideProcessRgba(uint64_t explicit_hash,
                                  const unsigned char *rgba,
                                  int width,
                                  int height,
                                  unsigned char **out_override_rgba,
                                  int *out_w,
                                  int *out_h)
{
    if (out_override_rgba != nullptr)
    {
        *out_override_rgba = nullptr;
    }
    if (out_w != nullptr)
    {
        *out_w = width;
    }
    if (out_h != nullptr)
    {
        *out_h = height;
    }
    if (rgba == nullptr || width <= 0 || height <= 0)
    {
        return 0;
    }

    const uint64_t hash = (explicit_hash != 0)
                              ? explicit_hash
                              : MioPan_TexOverrideHashRgba(rgba, width, height);
    if (hash == 0)
    {
        return 0;
    }

    std::string custom_path;
    bool should_dump = false;
    std::string session_copy;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_initialized)
        {
            MioPan_StorageEnsureLayout();
            RebuildCustomIndexLocked();
            g_initialized = true;
        }
        const auto found = g_custom_index.find(hash);
        if (found != g_custom_index.end())
        {
            custom_path = found->second;
        }
        else if (g_dump_enabled.load(std::memory_order_acquire) &&
                 g_dumped_hashes.find(hash) == g_dumped_hashes.end() &&
                 g_existing_dump_checked.find(hash) == g_existing_dump_checked.end())
        {
            g_existing_dump_checked.insert(hash);
            should_dump = true;
            session_copy = g_session_str;
        }
    }
  if (!custom_path.empty() && out_override_rgba != nullptr)
    {
        int dec_w = 0;
        int dec_h = 0;
        unsigned char *decoded = DecodePngUtf8(custom_path, &dec_w, &dec_h);
        if (decoded != nullptr)
        {
            *out_override_rgba = decoded;
            if (out_w != nullptr)
            {
                *out_w = dec_w;
            }
            if (out_h != nullptr)
            {
                *out_h = dec_h;
            }
            g_overridden_count.fetch_add(1, std::memory_order_relaxed);
            return 1;
        }
    }

    if (should_dump)
    {
        char session_dir[1024];
        if (MioPan_StoragePrepareDumpSessionDir(
                session_copy.c_str(), session_dir, sizeof(session_dir)) != 0)
        {
            const std::string filename = FormatHashHex(hash) + ".png";
            char dump_path[1024];
            if (MioPan_StorageJoin(session_dir, filename.c_str(),
                                   dump_path, sizeof(dump_path)) != 0)
            {
                const std::string dump_str(dump_path);
                const std::string direct_custom =
                    std::string(MioPan_StorageTexturesCustomDir()) + filename;
                if (!FileExistsUtf8(dump_str) && !FileExistsUtf8(direct_custom))
                {
                    if (WritePngUtf8(dump_str, rgba, width, height))
                    {
                        std::lock_guard<std::mutex> lock(g_mutex);
                        g_dumped_hashes.insert(hash);
                        g_dumped_count.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            }
        }
    }

    return 0;
}

} // extern "C"
namespace MioPanTexOverride
{

void DrawImGuiControls()
{
    bool dump = MioPan_TexOverrideGetDumpEnabled() != 0;
    if (ImGui::Checkbox("Live Dump Textures", &dump))
    {
        MioPan_TexOverrideSetDumpEnabled(dump ? 1 : 0);
    }
    if (ImGui::InputText("Dump Session Subfolder",
                         g_session_buf,
                         sizeof(g_session_buf)))
    {
        MioPan_TexOverrideSetDumpSession(g_session_buf);
    }
    if (ImGui::Button("Reload Custom Textures"))
    {
        MioPan_TexOverrideReloadCustomIndex();
    }
    ImGui::TextDisabled("Custom PNGs indexed: %zu | Dumped: %llu | Overridden: %llu",
                        MioPan_TexOverrideGetCustomIndexCount(),
                        static_cast<unsigned long long>(MioPan_TexOverrideGetDumpedCount()),
                        static_cast<unsigned long long>(MioPan_TexOverrideGetOverriddenCount()));
    ImGui::TextDisabled("Custom folder: %s", MioPan_StorageTexturesCustomDir());
}

} // namespace MioPanTexOverride

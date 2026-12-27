#include "miopan_android_paths.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_system.h>

#include <cctype>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

namespace
{

std::string NormalizeDir(std::string path)
{
    if (path.empty())
    {
        return "./";
    }
    for (char &ch : path)
    {
        if (ch == '\\')
        {
            ch = '/';
        }
    }
    while (path.size() > 1 && path.back() == '/')
    {
        path.pop_back();
    }
    if (path.back() != '/')
    {
        path += '/';
    }
    return path;
}

bool EnsureDirectory(const std::string &path)
{
    if (path.empty())
    {
        return false;
    }
    std::error_code ec;
    const std::filesystem::path fs_path = std::filesystem::u8path(path);
    if (std::filesystem::is_directory(fs_path, ec))
    {
        return true;
    }
    ec.clear();
    std::filesystem::create_directories(fs_path, ec);
    if (ec)
    {
        SDL_Log("MioPan storage: failed to create %s: %s",
                path.c_str(), ec.message().c_str());
        return false;
    }
  return true;
}

std::string SanitizeSegment(const char *raw)
{
    if (raw == nullptr || raw[0] == '\0')
    {
        return "act1";
    }
    std::string clean;
    for (const char *p = raw; *p != '\0'; ++p)
    {
        const unsigned char ch = static_cast<unsigned char>(*p);
        if (std::isalnum(ch) || ch == '_' || ch == '-' || ch == '.')
        {
            clean.push_back(static_cast<char>(ch));
        }
        else if (ch == ' ' || ch == '/' || ch == '\\')
        {
            clean.push_back('_');
        }
    }
    while (!clean.empty() && clean.front() == '.')
    {
        clean.erase(clean.begin());
    }
    if (clean.empty())
    {
        return "act1";
    }
    return clean;
}

std::string ComputeRootDir()
{
    const char *env = SDL_getenv("MIOPAN_USER_DIR");
    if (env != nullptr && env[0] != '\0')
    {
        std::string dir = NormalizeDir(env);
        EnsureDirectory(dir);
        SDL_Log("MioPan storage: root = %s (from MIOPAN_USER_DIR)", dir.c_str());
        return dir;
    }

#if defined(__ANDROID__) || defined(ANDROID)
    const char *ext_path = SDL_GetAndroidExternalStoragePath();
    if (ext_path != nullptr && ext_path[0] != '\0')
    {
        std::string dir = NormalizeDir(ext_path);
        if (EnsureDirectory(dir))
        {
            SDL_Log("MioPan storage: root = %s (Android external)", dir.c_str());
            return dir;
        }
    }
    const char *int_path = SDL_GetAndroidInternalStoragePath();
    if (int_path != nullptr && int_path[0] != '\0')
    {
        std::string dir = NormalizeDir(int_path);
        EnsureDirectory(dir);
      SDL_Log("MioPan storage: root = %s (Android internal fallback)", dir.c_str());
        return dir;
    }
#endif

    char *pref = SDL_GetPrefPath("Mikompilation", "MioPan");
    if (pref != nullptr && pref[0] != '\0')
    {
        std::string dir = NormalizeDir(pref);
        SDL_free(pref);
        EnsureDirectory(dir);
        SDL_Log("MioPan storage: root = %s", dir.c_str());
        return dir;
    }
    if (pref != nullptr)
    {
        SDL_free(pref);
    }

    std::string fallback = "MioPan/";
    EnsureDirectory(fallback);
    SDL_Log("MioPan storage: fallback root = %s (%s)",
            fallback.c_str(), SDL_GetError());
    return fallback;
}

const std::string &RootDir()
{
    static const std::string dir = ComputeRootDir();
    return dir;
}

const std::string &SubDir(const char *suffix, std::string &storage)
{
    if (storage.empty())
    {
        storage = RootDir() + suffix;
        EnsureDirectory(storage);
    }
    return storage;
}

int Emit(const std::string &value, char *out, size_t out_size)
{
    if (out == nullptr || out_size == 0)
    {
        return 0;
    }
    if (value.size() + 1 > out_size)
    {
        out[0] = '\0';
        return 0;
    }
    std::memcpy(out, value.c_str(), value.size() + 1);
    return 1;
}

} // namespace

extern "C" {
int MioPan_StorageIsAndroid(void)
{
#if defined(__ANDROID__) || defined(ANDROID)
    return 1;
#else
    return 0;
#endif
}

const char *MioPan_StorageRootDir(void)
{
    return RootDir().c_str();
}

const char *MioPan_StorageIsoDir(void)
{
    static std::string dir = RootDir() + "iso/";
    return SubDir("iso/", dir).c_str();
}

const char *MioPan_StorageSavesDir(void)
{
    static std::string dir = RootDir() + "memcard/";
    return SubDir("memcard/", dir).c_str();
}

const char *MioPan_StorageTexturesRootDir(void)
{
    static std::string dir = RootDir() + "textures/";
    return SubDir("textures/", dir).c_str();
}

const char *MioPan_StorageTexturesCustomDir(void)
{
    static std::string dir = RootDir() + "textures/custom/";
    return SubDir("textures/custom/", dir).c_str();
}

const char *MioPan_StorageModelsDir(void)
{
    static std::string dir = RootDir() + "models/";
    return SubDir("models/", dir).c_str();
}

int MioPan_StorageEnsureLayout(void)
{
    bool ok = EnsureDirectory(RootDir());
    ok = EnsureDirectory(MioPan_StorageIsoDir()) && ok;
    ok = EnsureDirectory(MioPan_StorageSavesDir()) && ok;
    ok = EnsureDirectory(MioPan_StorageTexturesRootDir()) && ok;
    ok = EnsureDirectory(RootDir() + "textures/dump/") && ok;
    ok = EnsureDirectory(MioPan_StorageTexturesCustomDir()) && ok;
    ok = EnsureDirectory(MioPan_StorageModelsDir()) && ok;
    return ok ? 1 : 0;
}

int MioPan_StoragePrepareDumpSessionDir(const char *session,
                                        char *out,
                                        size_t out_size)
{
  const std::string clean = SanitizeSegment(session);
    const std::string dir = RootDir() + "textures/dump/" + clean + "/";
    if (!EnsureDirectory(dir))
    {
        if (out != nullptr && out_size > 0)
        {
            out[0] = '\0';
        }
        return 0;
    }
    return Emit(dir, out, out_size);
}

int MioPan_StorageJoin(const char *dir_with_slash,
                       const char *filename,
                       char *out,
                       size_t out_size)
{
    if (dir_with_slash == nullptr || filename == nullptr || filename[0] == '\0')
    {
        if (out != nullptr && out_size > 0)
        {
            out[0] = '\0';
        }
        return 0;
    }
    return Emit(NormalizeDir(dir_with_slash) + filename, out, out_size);
}

} // extern "C"

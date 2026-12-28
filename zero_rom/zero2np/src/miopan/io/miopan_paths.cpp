#include "miopan_paths.h"

#include "miopan_android_paths.h"
#include "miopan_cdtable.h"
#include "miopan_file.h"
#include "miopan_iso9660.h"
#include "miopan_undub.h"
#include "../miopan_config.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include <cstdlib>
#include <cstring>

namespace
{

bool IsAssetUrl(const char *path)
{
    return path != nullptr && std::strncmp(path, "assets://", 9) == 0;
}

bool IsSlash(char ch)
{
    return ch == '/' || ch == '\\';
}

bool FileExists(const std::string &path)
{
    SDL_IOStream *io = SDL_IOFromFile(path.c_str(), "rb");
    if (io == nullptr)
    {
        return false;
    }
    SDL_CloseIO(io);
    return true;
}

bool DirExists(const std::string &path)
{
    std::error_code ec;
    return std::filesystem::is_directory(std::filesystem::u8path(path), ec);
}
bool IsFile(const std::string &path)
{
    SDL_PathInfo info;
    return SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_FILE;
}

std::string ForwardSlashes(std::string path)
{
    for (char &ch : path)
    {
        if (ch == '\\')
        {
            ch = '/';
        }
    }
    return path;
}

std::string WithTrailingSlash(std::string path)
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

std::string NormalizePs2Path(const char *name)
{
    if (name == nullptr)
    {
        return std::string();
    }
    const char *src = std::strchr(name, ':');
    src = (src != nullptr) ? src + 1 : name;
    while (IsSlash(*src))
    {
        src++;
    }
    std::string out;
    for (; *src != '\0' && *src != ';'; src++)
    {
        out += (*src == '\\') ? '/' : *src;
    }
    return out;
}
std::string SanitizeRelative(const char *name)
{
    std::string flat = NormalizePs2Path(name);
    std::string out;
    std::size_t i = 0;

    while (i < flat.size())
    {
        const std::size_t end = flat.find('/', i);
        const std::string part =
            flat.substr(i, end == std::string::npos ? std::string::npos : end - i);
        if (!part.empty() && part != "." && part != "..")
        {
            if (!out.empty())
            {
                out += '/';
            }
            out += part;
        }
        if (end == std::string::npos)
        {
            break;
        }
        i = end + 1;
    }
    return out;
}

std::string ParentOf(const std::string &path)
{
    std::size_t len = path.size();
    while (len > 0 && IsSlash(path[len - 1]))
    {
        len--;
    }
    while (len > 0 && !IsSlash(path[len - 1]))
    {
        len--;
    }
    while (len > 0 && IsSlash(path[len - 1]))
    {
        len--;
    }
    return (len == 0) ? std::string() : path.substr(0, len);
}

void AppendSearchRoots(std::vector<std::string> *out)
{
    const char *base = SDL_GetBasePath();
    if (base != nullptr && base[0] != '\0' && !IsAssetUrl(base))
    {
        std::string dir = base;
        for (int level = 0; level < 8 && !dir.empty(); level++)
        {
            out->push_back(dir);
            dir = ParentOf(dir);
        }
    }
    std::string cwd = ".";
    for (int level = 0; level < 4; level++)
    {
        out->push_back(cwd);
        cwd += "/..";
    }
}
void MigrateLegacyUserData(const std::string &user_dir)
{
    const char *base = SDL_GetBasePath();
    if (base == nullptr || base[0] == '\0' || IsAssetUrl(base))
    {
        return;
    }
    const std::filesystem::path legacy = std::filesystem::u8path(base);
    const std::filesystem::path target = std::filesystem::u8path(user_dir);
    std::error_code ec;
    if (std::filesystem::equivalent(legacy, target, ec))
    {
        return;
    }
    struct Item
    {
        const char *name;
        bool directory;
    };
    static const Item items[] = {
        {"miopan.ini", false},
        {"memcard", true},
    };
    for (const Item &item : items)
    {
        const std::filesystem::path from = legacy / item.name;
        const std::filesystem::path to = target / item.name;
        if (std::filesystem::exists(to, ec) || !std::filesystem::exists(from, ec))
        {
            continue;
        }
        if (item.directory)
        {
            std::filesystem::copy(from, to,
                                  std::filesystem::copy_options::recursive, ec);
        }
        else
        {
            std::filesystem::copy_file(from, to, ec);
        }
        if (ec)
        {
            SDL_Log("MioPan paths: could not carry %s over from %s: %s",
                    item.name, base, ec.message().c_str());
            ec.clear();
        }
        else
        {
            SDL_Log("MioPan paths: carried %s over from %s", item.name, base);
        }
    }
}

std::string ComputeUserDir()
{
    MioPan_StorageEnsureLayout();
    const std::string dir = WithTrailingSlash(MioPan_StorageRootDir());
    MigrateLegacyUserData(dir);
    SDL_Log("MioPan paths: user   = %s", dir.c_str());
    return dir;
}
const std::string &UserDir()
{
    static const std::string dir = ComputeUserDir();
    return dir;
}

bool LooksLikeDataRoot(const std::string &dir)
{
    const std::string root = WithTrailingSlash(dir);
    return FileExists(root + "IMG_BD.BIN") ||
           DirExists(root + "bin/data") ||
           DirExists(root + "bin2/data");
}

constexpr const char *kDiscArchive = "disc:/IMG_BD.BIN";
bool g_playing_from_disc = false;

int FindArchiveInImage(const std::string &path, MioPanIso9660::Entry &archive)
{
    MioPanIso9660::Image image;
    switch (image.Open(path))
    {
    case MioPanIso9660::OpenResult::Ok:
        break;
    case MioPanIso9660::OpenResult::Unreadable:
        return MIOPAN_GAMEFILE_UNREADABLE;
    case MioPanIso9660::OpenResult::NotAnImage:
        return MIOPAN_GAMEFILE_NOT_AN_IMAGE;
    }
    if (!image.Find("IMG_BD.BIN", archive) || archive.directory)
    {
        return MIOPAN_GAMEFILE_NOT_THE_GAME;
    }
    if (archive.offset > image.Size() || archive.size > image.Size() - archive.offset)
    {
        return MIOPAN_GAMEFILE_CUT_SHORT;
    }
    return MIOPAN_GAMEFILE_OK;
}

bool HoldsGameFiles(const std::string &where)
{
    if (IsFile(where))
    {
        MioPanIso9660::Entry archive;
        return FindArchiveInImage(where, archive) == MIOPAN_GAMEFILE_OK;
    }
    return LooksLikeDataRoot(where);
}

bool EndsWithIso(const std::string &name)
{
    if (name.size() < 4)
    {
        return false;
    }
    return SDL_strcasecmp(name.c_str() + name.size() - 4, ".iso") == 0;
}
std::string FindIsoInStorageDir()
{
    MioPan_StorageEnsureLayout();
    const std::string iso_dir = WithTrailingSlash(MioPan_StorageIsoDir());
    std::error_code ec;
    const std::filesystem::path dir_path = std::filesystem::u8path(iso_dir);
    if (!std::filesystem::is_directory(dir_path, ec))
    {
        return std::string();
    }
    for (const auto &entry : std::filesystem::directory_iterator(dir_path, ec))
    {
        if (ec)
        {
            break;
        }
        if (!entry.is_regular_file(ec))
        {
            continue;
        }
        const auto utf8 = entry.path().u8string();
        const std::string full_path(reinterpret_cast<const char *>(utf8.data()), utf8.size());
        if (!EndsWithIso(full_path))
        {
            continue;
        }
        MioPanIso9660::Entry archive;
        if (FindArchiveInImage(full_path, archive) == MIOPAN_GAMEFILE_OK)
        {
            return ForwardSlashes(full_path);
        }
    }
    return std::string();
}

std::string DiscoverDataDir()
{
    const std::string iso_dir = WithTrailingSlash(MioPan_StorageIsoDir());
    if (LooksLikeDataRoot(iso_dir))
    {
        return iso_dir;
    }
    std::vector<std::string> candidates;
    AppendSearchRoots(&candidates);
    const std::size_t direct = candidates.size();
    for (std::size_t i = 0; i < direct; i++)
    {
        candidates.push_back(WithTrailingSlash(candidates[i]) + "data");
    }
    for (const std::string &candidate : candidates)
    {
        if (LooksLikeDataRoot(candidate))
        {
            return candidate;
        }
    }
    return std::string();
}
const char *g_data_source = "not found";

std::string ComputeDataDir()
{
    std::string dir;
    MioPan_ConfigLoad();

    const char *env = SDL_getenv("MIOPAN_DATA_DIR");
    if (env != nullptr && env[0] != '\0')
    {
        dir = WithTrailingSlash(env);
        g_data_source = "MIOPAN_DATA_DIR";
        SDL_Log("MioPan paths: data   = %s  (from MIOPAN_DATA_DIR)", dir.c_str());
        if (!LooksLikeDataRoot(dir))
        {
            SDL_Log("MioPan paths: warning -- no IMG_BD.BIN or bin/data under "
                    "MIOPAN_DATA_DIR; the game will not find its files");
        }
        return dir;
    }

    const char *configured = miopan_config.paths.data_folder;
    if (configured[0] != '\0' && IsFile(configured))
    {
        const std::string image = ForwardSlashes(configured);
        MioPanIso9660::Entry archive;
        if (FindArchiveInImage(image, archive) == MIOPAN_GAMEFILE_OK)
        {
            MioPan_FileMapRegion(kDiscArchive, image.c_str(), archive.offset, archive.size);
            g_playing_from_disc = true;
            dir = WithTrailingSlash(ParentOf(image));
            g_data_source = "disc image";
            SDL_Log("MioPan paths: data   = %s  (disc image)", image.c_str());
            MioPan_ConfigSetDataFolder(image.c_str());
            return dir;
        }
    }

    const std::string wanted =
        (configured[0] != '\0') ? WithTrailingSlash(configured) : std::string();
    if (!wanted.empty() && LooksLikeDataRoot(wanted))
    {
        dir = wanted;
        g_data_source = "miopan.ini";
        SDL_Log("MioPan paths: data   = %s  (from miopan.ini)", dir.c_str());
        MioPan_ConfigSetDataFolder(dir.c_str());
        return dir;
    }

    const std::string storage_iso = FindIsoInStorageDir();
    if (!storage_iso.empty())
    {
        MioPanIso9660::Entry archive;
        if (FindArchiveInImage(storage_iso, archive) == MIOPAN_GAMEFILE_OK)
        {
            MioPan_FileMapRegion(kDiscArchive, storage_iso.c_str(),
                                 archive.offset, archive.size);
            g_playing_from_disc = true;
            dir = WithTrailingSlash(ParentOf(storage_iso));
            g_data_source = "external iso/";
            SDL_Log("MioPan paths: data   = %s  (auto from iso/)", storage_iso.c_str());
            MioPan_ConfigSetDataFolder(storage_iso.c_str());
            return dir;
        }
    }
    const std::string found = DiscoverDataDir();
    if (!found.empty())
    {
        dir = WithTrailingSlash(found);
        g_data_source = "found automatically";
        if (!wanted.empty())
        {
            SDL_Log("MioPan paths: [paths] data_folder = %s holds no IMG_BD.BIN "
                    "or bin/data; using %s instead",
                    wanted.c_str(), dir.c_str());
        }
        SDL_Log("MioPan paths: data   = %s  (discovered)", dir.c_str());
        MioPan_ConfigSetDataFolder(dir.c_str());
        return dir;
    }

    if (!wanted.empty())
    {
        dir = wanted;
        g_data_source = "miopan.ini";
        SDL_Log("MioPan paths: data   = %s  (from miopan.ini)", dir.c_str());
        SDL_Log("MioPan paths: warning -- no IMG_BD.BIN or bin/data there");
        return dir;
    }

    dir = WithTrailingSlash(MioPan_StorageIsoDir());
    SDL_Log("MioPan paths: no game files found. Place your .iso or IMG_BD.BIN in %s",
            dir.c_str());
    SDL_Log("MioPan paths: data   = %s  (fallback)", dir.c_str());
    return dir;
}

const std::string &DataDir()
{
    static const std::string dir = ComputeDataDir();
    return dir;
}

std::string ComputeAssetsDir()
{
    std::string dir;
    const char *base = SDL_GetBasePath();
    if (IsAssetUrl(base))
    {
        dir = "";
        SDL_Log("MioPan paths: assets = <APK>");
        return dir;
    }
    std::vector<std::string> candidates;
    AppendSearchRoots(&candidates);
    for (const std::string &candidate : candidates)
    {
        if (DirExists(WithTrailingSlash(candidate) + "resources/shaders"))
        {
            dir = WithTrailingSlash(candidate);
            SDL_Log("MioPan paths: assets = %s", dir.c_str());
            return dir;
        }
    }
    dir = WithTrailingSlash((base != nullptr && base[0] != '\0') ? base : ".");
    SDL_Log("MioPan paths: assets = %s  (no resources/shaders found there)", dir.c_str());
    return dir;
}
const std::string &AssetsDir()
{
    static const std::string dir = ComputeAssetsDir();
    return dir;
}

int Emit(const std::string &value, char *out, size_t out_size)
{
    if (out == nullptr || out_size == 0)
    {
        return 0;
    }
    if (value.size() + 1 > out_size)
    {
        SDL_Log("MioPan paths: path does not fit %zu bytes: %s",
                out_size, value.c_str());
        out[0] = '\0';
        return 0;
    }
    std::memcpy(out, value.c_str(), value.size() + 1);
    return 1;
}

} // namespace

extern "C" {

const char *MioPan_PathUserDir(void)
{
    return UserDir().c_str();
}

const char *MioPan_PathDataDir(void)
{
    return DataDir().c_str();
}

const char *MioPan_PathAssetsDir(void)
{
    return AssetsDir().c_str();
}

const char *MioPan_PathDataDirSource(void)
{
    DataDir();
    return g_data_source;
}

int MioPan_PathLooksLikeDataDir(const char *dir)
{
    if (dir == nullptr || dir[0] == '\0')
    {
        return 0;
    }
    return HoldsGameFiles(dir) ? 1 : 0;
}
int MioPan_PathHasGameFiles(void)
{
    MioPan_ConfigLoad();
    const char *env = SDL_getenv("MIOPAN_DATA_DIR");
    if (env != nullptr && env[0] != '\0')
    {
        return 1;
    }
    const char *configured = miopan_config.paths.data_folder;
    if (configured[0] != '\0' && HoldsGameFiles(configured))
    {
        return 1;
    }
    if (!FindIsoInStorageDir().empty())
    {
        return 1;
    }
    return DiscoverDataDir().empty() ? 0 : 1;
}

int MioPan_PathUseGameFile(const char *path)
{
    if (path == nullptr || !IsFile(path))
    {
        return MIOPAN_GAMEFILE_UNREADABLE;
    }
    const std::string file = ForwardSlashes(path);
    const std::string name = file.substr(file.find_last_of('/') + 1);
    std::string archive;
    std::string setting;
    if (SDL_strcasecmp(name.c_str(), "IMG_BD.BIN") == 0)
    {
        setting = WithTrailingSlash(ParentOf(file));
        archive = setting + "IMG_BD.BIN";
    }
    else
    {
        MioPanIso9660::Entry entry;
        const int found = FindArchiveInImage(file, entry);
        if (found != MIOPAN_GAMEFILE_OK)
        {
            return found;
        }
        MioPan_FileMapRegion(kDiscArchive, file.c_str(), entry.offset, entry.size);
        setting = file;
        archive = kDiscArchive;
    }
    if (MioPan_RomArchiveRelease(archive.c_str()) < 0)
    {
        return MIOPAN_GAMEFILE_OTHER_RELEASE;
    }
    MioPan_ConfigSetDataFolder(setting.c_str());
    SDL_Log("MioPan paths: the player chose %s", setting.c_str());
    return MIOPAN_GAMEFILE_OK;
}
int MioPan_PathResolveData(const char *ps2_name, char *out, size_t out_size)
{
    const std::string relative = NormalizePs2Path(ps2_name);
    if (relative.empty())
    {
        if (out != nullptr && out_size != 0)
        {
            out[0] = '\0';
        }
        return 0;
    }
    const std::string root = DataDir();
    {
        const std::string bare =
            (relative.compare(0, 3, "../") == 0) ? relative.substr(3) : relative;
        if (bare.compare(0, 5, "xbox/") == 0)
        {
            const std::string imported = std::string(MioPan_PathUserDir()) + bare;
            if (FileExists(imported))
            {
                return Emit(imported, out, out_size);
            }
        }
        char undub[1024];
        if (MioPan_UndubResolve(bare.c_str(), undub, sizeof(undub)) != 0)
        {
            return Emit(undub, out, out_size);
        }
    }
    if (g_playing_from_disc)
    {
        if (relative == "IMG_BD.BIN")
        {
            return Emit(kDiscArchive, out, out_size);
        }
        if (out != nullptr && out_size != 0)
        {
            out[0] = '\0';
        }
        return 0;
    }
    std::string tried[3];
    int count = 0;
    tried[count++] = root + relative;
    if (relative.compare(0, 3, "../") == 0)
    {
        tried[count++] = root + relative.substr(3);
    }
    const std::string bare =
        (relative.compare(0, 3, "../") == 0) ? relative.substr(3) : relative;
    if (bare.compare(0, 4, "bin/") == 0)
    {
        tried[count++] = root + "bin2/" + bare.substr(4);
    }
    for (int i = 0; i < count; i++)
    {
        if (FileExists(tried[i]))
        {
            return Emit(tried[i], out, out_size);
        }
    }
    if (out != nullptr && out_size != 0)
    {
        out[0] = '\0';
    }
    return 0;
}
int MioPan_PathResolveAsset(const char *relative, char *out, size_t out_size)
{
    if (relative == nullptr || relative[0] == '\0')
    {
        if (out != nullptr && out_size != 0)
        {
            out[0] = '\0';
        }
        return 0;
    }
    const std::string path = AssetsDir() + relative;
    if (!FileExists(path))
    {
        if (out != nullptr && out_size != 0)
        {
            out[0] = '\0';
        }
        return 0;
    }
    return Emit(path, out, out_size);
}

int MioPan_PathResolveUser(const char *relative, char *out, size_t out_size)
{
    const std::string safe = SanitizeRelative(relative);
    if (safe.empty())
    {
        if (out != nullptr && out_size != 0)
        {
            out[0] = '\0';
        }
        return 0;
    }
    return Emit(UserDir() + safe, out, out_size);
}

int MioPan_PathPrepareUser(const char *relative, char *out, size_t out_size)
{
    char path[1024];
    if (MioPan_PathResolveUser(relative, path, sizeof(path)) == 0)
    {
        if (out != nullptr && out_size != 0)
        {
            out[0] = '\0';
        }
        return 0;
    }
    const std::string full(path);
    const std::size_t slash = full.find_last_of('/');
    if (slash != std::string::npos)
    {
        const std::string parent = full.substr(0, slash);
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::u8path(parent), ec);
        if (ec)
        {
            SDL_Log("MioPan paths: could not create %s: %s",
                    parent.c_str(), ec.message().c_str());
            if (out != nullptr && out_size != 0)
            {
                out[0] = '\0';
            }
            return 0;
        }
    }
    return Emit(full, out, out_size);
}

} // extern "C"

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

mf = pick("AndroidManifest.xml.in")
if "MANAGE_EXTERNAL_STORAGE" not in mf.read_text(encoding="utf-8"):
    patch_one(mf, [
        ("perms", '    <uses-permission android:name="android.permission.VIBRATE" />',
         '    <uses-permission android:name="android.permission.VIBRATE" />\n'
         '    <uses-permission android:name="android.permission.READ_EXTERNAL_STORAGE" />\n'
         '    <uses-permission android:name="android.permission.WRITE_EXTERNAL_STORAGE" />\n'
         '    <uses-permission android:name="android.permission.MANAGE_EXTERNAL_STORAGE" />'),
        ("legacy", '        android:extractNativeLibs="true"',
         '        android:extractNativeLibs="true"\n        android:requestLegacyExternalStorage="true"'),
    ])

mp = pick("miopan_paths.cpp")
if "PublicAndroidRoot" not in mp.read_text(encoding="utf-8"):
    PUB_FN = (
        "#ifdef __ANDROID__\nstd::string PublicAndroidRoot()\n{\n"
        '    const std::string pub = "/storage/emulated/0/Download/MioPan";\n    std::error_code ec;\n'
        '    std::filesystem::create_directories(std::filesystem::u8path(pub + "/iso"), ec);\n'
        '    if (!ec)\n    {\n'
        '        std::filesystem::create_directories(std::filesystem::u8path(pub + "/textures/custom"), ec);\n'
        '        std::filesystem::create_directories(std::filesystem::u8path(pub + "/glb"), ec);\n'
        '        ec.clear();\n        const std::string probe = pub + "/.miopan_write_test";\n'
        '        SDL_IOStream *io = SDL_IOFromFile(probe.c_str(), "wb");\n'
        "        if (io != nullptr) { SDL_CloseIO(io); std::filesystem::remove(std::filesystem::u8path(probe), ec); return pub; }\n"
        "    }\n    return std::string();\n}\n#endif\n\nstd::string ComputeUserDir()"
    )
    USER_OLD = "std::string ComputeUserDir()\n{\n    MioPan_StorageEnsureLayout();\n    const std::string dir = WithTrailingSlash(MioPan_StorageRootDir());"
    USER_NEW = (
        "std::string ComputeUserDir()\n{\n    MioPan_StorageEnsureLayout();\n#ifdef __ANDROID__\n"
        "    const std::string pub = PublicAndroidRoot();\n"
        "    const std::string dir = WithTrailingSlash(!pub.empty() ? pub : MioPan_StorageRootDir());\n"
        "#else\n    const std::string dir = WithTrailingSlash(MioPan_StorageRootDir());\n#endif"
    )
    ISO_OLD = (
        "std::string FindIsoInStorageDir()\n{\n    MioPan_StorageEnsureLayout();\n"
        "    const std::string iso_dir = WithTrailingSlash(MioPan_StorageIsoDir());\n    std::error_code ec;\n"
        "    const std::filesystem::path dir_path = std::filesystem::u8path(iso_dir);\n"
        "    if (!std::filesystem::is_directory(dir_path, ec))\n    {\n        return std::string();\n    }\n"
        "    for (const auto &entry : std::filesystem::directory_iterator(dir_path, ec))\n    {\n"
        "        if (ec)\n        {\n            break;\n        }\n"
        "        if (!entry.is_regular_file(ec))\n        {\n            continue;\n        }\n"
        "        const auto utf8 = entry.path().u8string();\n"
        "        const std::string full_path(reinterpret_cast<const char *>(utf8.data()), utf8.size());\n"
        "        if (!EndsWithIso(full_path))\n        {\n            continue;\n        }\n"
        "        MioPanIso9660::Entry archive;\n"
        "        if (FindArchiveInImage(full_path, archive) == MIOPAN_GAMEFILE_OK)\n        {\n"
        "            return ForwardSlashes(full_path);\n        }\n    }\n    return std::string();\n}"
    )
    ISO_NEW = (
        "std::string FindIsoInStorageDir()\n{\n    MioPan_StorageEnsureLayout();\n"
        "    std::vector<std::string> iso_dirs;\n    iso_dirs.push_back(WithTrailingSlash(MioPan_StorageIsoDir()));\n#ifdef __ANDROID__\n"
        '    iso_dirs.push_back("/storage/emulated/0/Download/MioPan/iso/");\n'
        '    iso_dirs.push_back("/storage/emulated/0/Download/MioPan/");\n'
        '    iso_dirs.push_back("/storage/emulated/0/MioPan/iso/");\n'
        '    iso_dirs.push_back("/storage/emulated/0/MioPan/");\n'
        '    iso_dirs.push_back("/storage/emulated/0/Download/");\n#endif\n'
        "    for (const std::string &iso_dir : iso_dirs)\n    {\n        std::error_code ec;\n"
        "        const std::filesystem::path dir_path = std::filesystem::u8path(iso_dir);\n"
        "        if (!std::filesystem::is_directory(dir_path, ec)) continue;\n"
        "        std::filesystem::recursive_directory_iterator it(dir_path, std::filesystem::directory_options::skip_permission_denied, ec);\n"
        "        std::filesystem::recursive_directory_iterator end;\n"
        "        for (; it != end; it.increment(ec))\n        {\n"
        "            if (ec) { ec.clear(); continue; }\n"
        "            if (it.depth() >= 2) it.disable_recursion_pending();\n"
        "            if (!it->is_regular_file(ec)) { ec.clear(); continue; }\n"
        "            const auto utf8 = it->path().u8string();\n"
        "            const std::string full_path(reinterpret_cast<const char *>(utf8.data()), utf8.size());\n"
        "            if (!EndsWithIso(full_path)) continue;\n            MioPanIso9660::Entry archive;\n"
        "            if (FindArchiveInImage(full_path, archive) == MIOPAN_GAMEFILE_OK) return ForwardSlashes(full_path);\n"
        "        }\n    }\n    return std::string();\n}"
    )
    DISC_OLD = "std::string DiscoverDataDir()\n{\n    const std::string iso_dir = WithTrailingSlash(MioPan_StorageIsoDir());\n    if (LooksLikeDataRoot(iso_dir))\n    {\n        return iso_dir;\n    }"
    DISC_NEW = (
        "std::string DiscoverDataDir()\n{\n    const std::string iso_dir = WithTrailingSlash(MioPan_StorageIsoDir());\n"
        "    if (LooksLikeDataRoot(iso_dir)) return iso_dir;\n#ifdef __ANDROID__\n"
        '    for (const char *pub_dir : {"/storage/emulated/0/Download/MioPan/iso/", "/storage/emulated/0/Download/MioPan/", "/storage/emulated/0/MioPan/iso/", "/storage/emulated/0/MioPan/", "/storage/emulated/0/Download/"})\n'
        "        if (LooksLikeDataRoot(pub_dir)) return pub_dir;\n"
        '    { std::error_code ec; const std::filesystem::path dl = std::filesystem::u8path("/storage/emulated/0/Download");\n'
        "      for (const auto &e : std::filesystem::directory_iterator(dl, std::filesystem::directory_options::skip_permission_denied, ec))\n"
        "      { if (ec) break; if (!e.is_directory(ec)) continue;\n"
        "        const auto u = e.path().u8string(); const std::string sub(reinterpret_cast<const char *>(u.data()), u.size());\n"
        "        if (LooksLikeDataRoot(sub)) return WithTrailingSlash(sub); } }\n#endif"
    )
    patch_one(mp, [("pub_fn", "std::string ComputeUserDir()", PUB_FN), ("user_dir", USER_OLD, USER_NEW), ("iso_dir", ISO_OLD, ISO_NEW), ("disc_dir", DISC_OLD, DISC_NEW)])

tx = pick("miopan_texture_override.cpp")
if "EffectiveCustomDir" not in tx.read_text(encoding="utf-8"):
    EFF_FN = (
        "std::string EffectiveCustomDir()\n{\n"
        '    std::string dir = std::string(MioPan_PathUserDir()) + "textures/custom/";\n'
        "    std::error_code ec;\n"
        "    std::filesystem::create_directories(std::filesystem::u8path(dir), ec);\n"
        "    return dir;\n}\n\n"
        "std::string EffectiveDumpDir(const std::string &session)\n{\n"
        '    std::string dir = std::string(MioPan_PathUserDir()) + "textures/dump/";\n'
        '    if (!session.empty()) dir += session + "/";\n'
        "    std::error_code ec;\n"
        "    std::filesystem::create_directories(std::filesystem::u8path(dir), ec);\n"
        "    return dir;\n}\n\nvoid RebuildCustomIndexLocked()"
    )
    DUMP_OLD = (
        "        char session_dir[1024];\n"
        "        if (MioPan_StoragePrepareDumpSessionDir(\n"
        "                session_copy.c_str(), session_dir, sizeof(session_dir)) != 0)\n"
        "        {\n            const std::string filename = FormatHashHex(hash) + \".png\";\n"
        "            char dump_path[1024];\n"
        "            if (MioPan_StorageJoin(session_dir, filename.c_str(),\n"
        "                                   dump_path, sizeof(dump_path)) != 0)\n"
        "            {\n                const std::string dump_str(dump_path);\n"
        "                const std::string direct_custom =\n"
        "                    std::string(MioPan_StorageTexturesCustomDir()) + filename;"
    )
    DUMP_NEW = (
        "        {\n            const std::string filename = FormatHashHex(hash) + \".png\";\n"
        "            {\n                const std::string dump_str = EffectiveDumpDir(session_copy) + filename;\n"
        "                const std::string direct_custom = EffectiveCustomDir() + filename;"
    )
    patch_one(tx, [
        ("inc", '#include "../io/miopan_android_paths.h"\n', '#include "../io/miopan_android_paths.h"\n#include "../io/miopan_paths.h"\n'),
        ("eff", "void RebuildCustomIndexLocked()", EFF_FN),
        ("root", "    const std::string root = MioPan_StorageTexturesCustomDir();", "    const std::string root = EffectiveCustomDir();"),
        ("dump", DUMP_OLD, DUMP_NEW),
        ("ui", "MioPan_StorageTexturesCustomDir()", "EffectiveCustomDir().c_str()"),
    ])

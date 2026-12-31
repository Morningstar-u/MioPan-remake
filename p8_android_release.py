from pathlib import Path

def pick(name):
    m = list(Path(".").rglob(name))
    if len(m) != 1:
        raise RuntimeError(f"Expected 1 {name}, found {m}")
    return m[0]

def replace_once(text, old, new, tag):
    n = text.count(old)
    if n != 1:
        raise RuntimeError(f"[{tag}] matched {n}x (expected 1x)")
    return text.replace(old, new, 1)

# 1. Create android/MioPanActivity.java (SDLActivity subclass with runtime storage prompt)
java_path = Path("android/MioPanActivity.java")
java_path.parent.mkdir(parents=True, exist_ok=True)
java_code = '''package io.github.mikompilation.miopan;

import android.Manifest;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import java.io.File;
import org.libsdl.app.SDLActivity;

public class MioPanActivity extends SDLActivity {
    private boolean mStoragePrompted = false;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        ensureStorageAccess();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (hasStorageAccess()) {
            ensurePublicDirs();
        }
    }

    private boolean hasStorageAccess() {
        if (Build.VERSION.SDK_INT >= 30) {
            return Environment.isExternalStorageManager();
        }
        if (Build.VERSION.SDK_INT >= 23) {
            return checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE)
                == PackageManager.PERMISSION_GRANTED;
        }
        return true;
    }

    private void ensureStorageAccess() {
        if (hasStorageAccess()) {
            ensurePublicDirs();
            return;
        }
        if (mStoragePrompted) {
            return;
        }
        mStoragePrompted = true;
        if (Build.VERSION.SDK_INT >= 30) {
            try {
                Intent i = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
                i.setData(Uri.parse("package:" + getPackageName()));
                startActivity(i);
            } catch (Throwable t) {
                try {
                    startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                } catch (Throwable ignored) {}
            }
        } else if (Build.VERSION.SDK_INT >= 23) {
            try {
                requestPermissions(new String[]{
                    Manifest.permission.READ_EXTERNAL_STORAGE,
                    Manifest.permission.WRITE_EXTERNAL_STORAGE
                }, 1001);
            } catch (Throwable ignored) {}
        }
    }

    private void ensurePublicDirs() {
        try {
            File root = new File(Environment.getExternalStoragePublicDirectory(
                Environment.DIRECTORY_DOWNLOADS), "MioPan");
            String[] subs = { "iso", "saves", "textures/custom", "textures/dump", "glb" };
            for (String sub : subs) {
                File d = new File(root, sub);
                if (!d.exists()) {
                    d.mkdirs();
                }
            }
        } catch (Throwable ignored) {}
    }
}
'''
java_path.write_text(java_code, encoding="utf-8")
print(f"OK WROTE: {java_path}")

# 2. Point AndroidManifest.xml.in to MioPanActivity
manifest = pick("AndroidManifest.xml.in")
m_raw = manifest.read_bytes().decode("utf-8")
m_crlf = "\r\n" in m_raw
m_txt = m_raw.replace("\r\n", "\n")
if "MioPanActivity" not in m_txt:
    m_txt = replace_once(
        m_txt,
        'android:name="org.libsdl.app.SDLActivity"',
        'android:name="io.github.mikompilation.miopan.MioPanActivity"',
        "manifest_activity",
    )
    if m_crlf:
        m_txt = m_txt.replace("\n", "\r\n")
    manifest.write_bytes(m_txt.encode("utf-8"))
    print(f"OK UPDATED: {manifest}")

# 3. Compile MioPanActivity.java and bundle into classes.dex via miopan_android.cmake
ma = pick("miopan_android.cmake")
a_raw = ma.read_bytes().decode("utf-8")
a_crlf = "\r\n" in a_raw
a_txt = a_raw.replace("\r\n", "\n")
if "MioPanActivity.java" not in a_txt:
    OLD_DEX = (
        "add_custom_command(\n"
        '        OUTPUT "${MIOPAN_ANDROID_CLASSES_DEX}"\n'
        '        COMMAND "${CMAKE_COMMAND}" -E remove_directory\n'
        '                "${MIOPAN_ANDROID_DEX_DIR}"\n'
        '        COMMAND "${CMAKE_COMMAND}" -E make_directory\n'
        '                "${MIOPAN_ANDROID_DEX_DIR}"\n'
        '        COMMAND "${D8_BIN}"\n'
        '                "${MIOPAN_ANDROID_SDL_JAR}"\n'
        '                --lib "${SDL_ANDROID_PLATFORM_ANDROID_JAR}"\n'
        '                --output "${MIOPAN_ANDROID_DEX_DIR}"\n'
        "        DEPENDS ${MIOPAN_ANDROID_SDL_JAR_DEPENDS}\n"
        "        VERBATIM)"
    )
    NEW_DEX = (
        'set(MIOPAN_ANDROID_APP_JAVA_CLASSES "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/MioPan-app-jar.dir/classes")\n'
        'set(MIOPAN_ANDROID_APP_JAR "${CMAKE_BINARY_DIR}/android/MioPanApp.jar")\n'
        "add_custom_command(\n"
        '        OUTPUT "${MIOPAN_ANDROID_APP_JAR}"\n'
        '        COMMAND "${CMAKE_COMMAND}" -E remove_directory "${MIOPAN_ANDROID_APP_JAVA_CLASSES}"\n'
        '        COMMAND "${CMAKE_COMMAND}" -E make_directory "${MIOPAN_ANDROID_APP_JAVA_CLASSES}"\n'
        '        COMMAND "${Java_JAVAC_EXECUTABLE}"\n'
        "                -source 1.8 -target 1.8 -encoding utf-8\n"
        '                -bootclasspath "${SDL_ANDROID_PLATFORM_ANDROID_JAR}"\n'
        '                -cp "${MIOPAN_ANDROID_SDL_JAR}"\n'
        '                -d "${MIOPAN_ANDROID_APP_JAVA_CLASSES}"\n'
        '                "${CMAKE_SOURCE_DIR}/android/MioPanActivity.java"\n'
        '        COMMAND "${Java_JAR_EXECUTABLE}" cf "${MIOPAN_ANDROID_APP_JAR}"\n'
        '                -C "${MIOPAN_ANDROID_APP_JAVA_CLASSES}" .\n'
        '        DEPENDS ${MIOPAN_ANDROID_SDL_JAR_DEPENDS} "${CMAKE_SOURCE_DIR}/android/MioPanActivity.java"\n'
        "        VERBATIM)\n"
        "add_custom_command(\n"
        '        OUTPUT "${MIOPAN_ANDROID_CLASSES_DEX}"\n'
        '        COMMAND "${CMAKE_COMMAND}" -E remove_directory\n'
        '                "${MIOPAN_ANDROID_DEX_DIR}"\n'
        '        COMMAND "${CMAKE_COMMAND}" -E make_directory\n'
        '                "${MIOPAN_ANDROID_DEX_DIR}"\n'
        '        COMMAND "${D8_BIN}"\n'
        '                "${MIOPAN_ANDROID_SDL_JAR}"\n'
        '                "${MIOPAN_ANDROID_APP_JAR}"\n'
        '                --lib "${SDL_ANDROID_PLATFORM_ANDROID_JAR}"\n'
        '                --output "${MIOPAN_ANDROID_DEX_DIR}"\n'
        '        DEPENDS ${MIOPAN_ANDROID_SDL_JAR_DEPENDS} "${MIOPAN_ANDROID_APP_JAR}"\n'
        "        VERBATIM)"
    )
    a_txt = replace_once(a_txt, OLD_DEX, NEW_DEX, "miopan_android_dex")
    if a_crlf:
        a_txt = a_txt.replace("\n", "\r\n")
    ma.write_bytes(a_txt.encode("utf-8"))
    print(f"OK UPDATED: {ma}")

print("SELESAI: p8_android_release.py")
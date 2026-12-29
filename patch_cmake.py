from pathlib import Path
import re

root = Path(".")
target_name = "miopan_remake_camera.cpp"
new_name = "miopan_camera_springs.cpp"
pattern = re.compile(r"^([ \t]*)(.*)" + re.escape(target_name) + r"(.*)$")

found = 0
updated = 0

for cmake in root.rglob("CMakeLists.txt"):
    text = cmake.read_text(encoding="utf-8")
    if target_name not in text:
        continue
    found += 1
    if new_name in text:
        print(f"[SKIP] Sudah ada di: {cmake}")
        continue

    lines = text.splitlines(keepends=True)
    out = []
    changed = False
    for line in lines:
        out.append(line)
        m = pattern.match(line.rstrip("\r\n"))
        if m and not changed:
            eol = "\r\n" if line.endswith("\r\n") else ("\n" if line.endswith("\n") else "")
            indent, prefix, suffix = m.group(1), m.group(2), m.group(3)
            out.append(f"{indent}{prefix}{new_name}{suffix}{eol}")
            changed = True

    if changed:
        cmake.write_text("".join(out), encoding="utf-8")
        updated += 1
        print(f"[OK] Ditambahkan ke: {cmake}")

if found == 0:
    print("[ERR] Tidak ditemukan CMakeLists.txt yang memuat miopan_remake_camera.cpp")
else:
    print(f"Selesai. Ditemukan: {found}, Diupdate: {updated}")

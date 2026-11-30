#!/usr/bin/env python3
"""Package the main mod and the translation mods into dist/*.zip.

    python tools/package.py [--build build/release] [--version 0.1.0]

Main mod:   SKSE/Plugins/SkyrimWarband.dll, SKSE/Plugins/SkyrimWarband/** (data, esp_forms.json),
            SkyrimWarband.esp, SEQ/, Strings/ (English under all 9 language names).
zh-CN mod:  SKSE/Plugins/SkyrimWarband/lang/zh-CN/**, Strings/SkyrimWarband_chinese.*
Developer-only files (dev/) are excluded; devTools must be false in the shipped settings.
"""
import argparse, json, os, re, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def version_from_cmake():
    text = open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8").read()
    return re.search(r"project\(SkyrimWarband VERSION ([0-9.]+)", text).group(1)


def add_tree(z, src, arc_prefix, skip=lambda rel: False):
    count = 0
    for base, _, files in os.walk(src):
        for f in sorted(files):
            full = os.path.join(base, f)
            rel = os.path.relpath(full, src).replace("\\", "/")
            if f == ".gitkeep" or skip(rel):
                continue
            z.write(full, f"{arc_prefix}{rel}")
            count += 1
    return count


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", default=os.path.join(ROOT, "build", "release"))
    ap.add_argument("--version", default=version_from_cmake())
    a = ap.parse_args()
    dist = os.path.join(ROOT, "dist")
    os.makedirs(dist, exist_ok=True)

    settings = json.load(open(os.path.join(ROOT, "data", "SKSE", "Plugins", "SkyrimWarband", "settings.json"), encoding="utf-8"))
    if settings.get("devTools"):
        raise SystemExit("settings.json has devTools = true; turn it off before packaging")
    manifest = json.load(open(os.path.join(ROOT, "localization", "zh-CN", "SKSE", "Plugins", "SkyrimWarband", "lang", "zh-CN", "manifest.json"), encoding="utf-8"))
    if manifest.get("targetVersion") != a.version:
        raise SystemExit(f"zh-CN manifest targets {manifest.get('targetVersion')}, expected {a.version}")

    dll = os.path.join(a.build, "SkyrimWarband.dll")
    esp_dir = os.path.join(a.build, "esp")
    forms = os.path.join(a.build, "esp_forms.json")
    for need in (dll, os.path.join(esp_dir, "SkyrimWarband.esp"), forms):
        if not os.path.exists(need):
            raise SystemExit(f"missing build output: {need} (build the release preset first)")

    main_zip = os.path.join(dist, f"SkyrimWarband-{a.version}.zip")
    with zipfile.ZipFile(main_zip, "w", zipfile.ZIP_DEFLATED) as z:
        z.write(dll, "SKSE/Plugins/SkyrimWarband.dll")
        n = add_tree(z, os.path.join(ROOT, "data"), "", skip=lambda rel: "/dev/" in rel or rel.endswith("esp_forms.json") or "/_spike." in rel)
        z.write(forms, "SKSE/Plugins/SkyrimWarband/esp_forms.json")
        n += add_tree(z, esp_dir, "")
    zh_zip = os.path.join(dist, f"SkyrimWarband-zh-CN-{a.version}.zip")
    with zipfile.ZipFile(zh_zip, "w", zipfile.ZIP_DEFLATED) as z:
        m = add_tree(z, os.path.join(ROOT, "localization", "zh-CN"), "")
        m += add_tree(z, os.path.join(a.build, "esp-l10n", "zh"), "")
    for path in (main_zip, zh_zip):
        with zipfile.ZipFile(path) as z:
            names = z.namelist()
        print(f"{os.path.basename(path)}: {len(names)} files, {os.path.getsize(path) // 1024} KB")


if __name__ == "__main__":
    main()
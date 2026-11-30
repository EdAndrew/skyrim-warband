#!/usr/bin/env python3
"""Text freeze check (L10N-10): list every text that still needs a translation.

Compares the English base with a target language (default zh-CN):

- ui.json and data.json (data/SKSE/Plugins/SkyrimWarband/lang/en/ vs
  localization/<code>/SKSE/Plugins/SkyrimWarband/lang/<code>/): keys with English
  text that are absent or empty in the translation, keys whose {placeholders}
  differ, and extra keys that only exist in the translation;
- every {"en": ...} text object in esp/src/plugin.json and esp/src/report_lines.json
  that lacks a non-empty translation ("zh" for zh-CN).

Writes docs/l10n/pending-<code>.md and exits with 1 if anything is pending, so it
can be used as a pre-release check. Extra keys are listed but do not fail the check
(data.json translations also name preset records that have no English entry).

Usage: python tools/l10n/export_pending.py [--lang zh-CN] [--esp-key zh] [--out FILE]
"""

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LANG_DIR = Path("SKSE/Plugins/SkyrimWarband/lang")
TABLES = ("ui.json", "data.json")
ESP_SOURCES = ("esp/src/plugin.json", "esp/src/report_lines.json")
# language code -> key used inside {"en": ..., "zh": ...} text objects of the plugin sources
ESP_KEYS = {"zh-CN": "zh"}
PLACEHOLDER = re.compile(r"\{([A-Za-z_][A-Za-z0-9_]*)\}")
# Language-specific forms of an argument that the code passes alongside the English one
# (src/game/Text.cpp: "order.number" gets {n} and {cn}, the number in Chinese numerals).
ALTERNATIVE_PLACEHOLDERS = {"cn": "n"}


def placeholders(text):
    return {ALTERNATIVE_PLACEHOLDERS.get(name, name) for name in PLACEHOLDER.findall(text)}
BT = "`"


def load_json(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def load_table(path):
    """String entries of a flat ui.json / data.json; an absent file is an empty table."""
    if not path.exists():
        return {}
    data = load_json(path)
    return {k: v for k, v in data.items() if isinstance(v, str)}


def is_meta(key):
    return key.startswith("_")


def diff_tables(base, translation):
    """Same rules as the runtime check (src/l10n/Completeness.h): metadata keys ('_...')
    are ignored and a key whose English text is empty needs no translation."""
    missing = sorted(k for k, v in base.items() if not is_meta(k) and v and not translation.get(k))
    extra = sorted(k for k in translation if not is_meta(k) and k not in base)
    mismatched = sorted(
        k for k, v in base.items()
        if not is_meta(k) and v and translation.get(k)
        and placeholders(v) != placeholders(translation[k]))
    return missing, extra, mismatched


def find_text_objects(node, path="$"):
    """Yields (path, object) for every dict with a string "en" member."""
    if isinstance(node, dict):
        if isinstance(node.get("en"), str):
            yield path, node
        for key, value in node.items():
            if key.startswith("_"):
                continue
            yield from find_text_objects(value, f"{path}.{key}")
    elif isinstance(node, list):
        for index, value in enumerate(node):
            label = f"{path}[{index}]"
            if isinstance(value, dict):
                ident = value.get("edid") or value.get("id")
                if isinstance(ident, str) and ident:
                    label = f"{path}[{ident}]"
            yield from find_text_objects(value, label)


def translation_dir(root, code):
    for candidate in (root / "localization" / code / LANG_DIR / code, root / "data" / LANG_DIR / code):
        if candidate.exists():
            return candidate
    return root / "localization" / code / LANG_DIR / code


def code_span(text):
    return f"{BT}{text}{BT}"


def cell(text):
    text = str(text).replace("\r", "").replace("\n", " / ").replace("|", "\\|")
    return code_span(text) if text else ""


def collect(root, code, esp_key):
    base_dir = root / "data" / LANG_DIR / "en"
    target_dir = translation_dir(root, code)
    pending, extras, mismatches = [], [], []
    for name in TABLES:
        base = load_table(base_dir / name)
        translation = load_table(target_dir / name)
        missing, extra, mismatched = diff_tables(base, translation)
        pending += [(name, key, base[key]) for key in missing]
        extras += [(name, key, translation[key]) for key in extra]
        mismatches += [(name, key, base[key], translation[key]) for key in mismatched]
    for rel in ESP_SOURCES:
        source = root / rel
        if not source.exists():
            continue
        for path, obj in find_text_objects(load_json(source)):
            if obj["en"] and not (isinstance(obj.get(esp_key), str) and obj[esp_key].strip()):
                pending.append((rel, path, obj["en"]))
    return target_dir, pending, extras, mismatches


def manifest_version(target_dir):
    manifest = target_dir / "manifest.json"
    if manifest.exists():
        return load_json(manifest).get("targetVersion", "")
    return ""


def plugin_version(root):
    match = re.search(r"project\(\s*\S+\s+VERSION\s+([0-9.]+)", (root / "CMakeLists.txt").read_text(encoding="utf-8"))
    return match.group(1) if match else ""


def render(code, target_dir, root, pending, extras, placeholder_rows):
    target = manifest_version(target_dir)
    version = plugin_version(root)
    lines = [
        f"# Pending translations: {code}",
        "",
        f"Generated by {code_span('tools/l10n/export_pending.py')} (L10N-10 text freeze). Do not edit by hand.",
        "",
        f"- Translation folder: {code_span(target_dir.relative_to(root).as_posix())}",
        f"- manifest.json targetVersion: {target or '(missing)'}; plugin version: {version or '?'}",
        f"- Pending texts: {len(pending)}; placeholder mismatches: {len(placeholder_rows)}; extra keys: {len(extras)}",
        "",
        "## Pending texts",
        "",
    ]
    if pending:
        lines += ["| File | Key / path | English text |", "|---|---|---|"]
        lines += [f"| {f} | {cell(k)} | {cell(t)} |" for f, k, t in pending]
    else:
        lines.append("None: every English text has a translation.")
    lines += ["", "## Placeholder mismatches", ""]
    if placeholder_rows:
        lines += ["| File | Key | English text | Translation |", "|---|---|---|---|"]
        lines += [f"| {f} | {cell(k)} | {cell(e)} | {cell(t)} |" for f, k, e, t in placeholder_rows]
    else:
        lines.append("None.")
    lines += ["", "## Extra keys (only in the translation)", "",
              "Not an error: data.json translations also name preset records. Remove keys that the English base dropped.", ""]
    if extras:
        lines += ["| File | Key | Translation |", "|---|---|---|"]
        lines += [f"| {f} | {cell(k)} | {cell(t)} |" for f, k, t in extras]
    else:
        lines.append("None.")
    if target and version and target != version:
        lines += ["", f"Note: the translation targets {target}, the plugin is {version}. "
                      "Set manifest.json targetVersion once the translation is complete, "
                      "otherwise players see the 'translation outdated' health warning."]
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--lang", default="zh-CN", help="target language code (default zh-CN)")
    parser.add_argument("--esp-key", help="key of the translation in plugin text objects (default: zh for zh-CN, else the code)")
    parser.add_argument("--root", type=Path, default=ROOT, help="repository root")
    parser.add_argument("--out", type=Path, help="report file (default docs/l10n/pending-<code>.md)")
    args = parser.parse_args()

    root = args.root.resolve()
    esp_key = args.esp_key or ESP_KEYS.get(args.lang, args.lang)
    target_dir, pending, extras, placeholder_rows = collect(root, args.lang, esp_key)
    out = args.out or root / "docs" / "l10n" / f"pending-{args.lang}.md"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(render(args.lang, target_dir, root, pending, extras, placeholder_rows), encoding="utf-8", newline="\n")

    print(f"{args.lang}: {len(pending)} pending, {len(placeholder_rows)} placeholder mismatch(es), {len(extras)} extra key(s) -> {out}")
    for f, k, t in pending[:20]:
        print(f"  pending  {f}: {k} = {t!r}")
    for f, k, _, _ in placeholder_rows[:20]:
        print(f"  placeholders differ  {f}: {k}")
    return 1 if pending or placeholder_rows else 0


if __name__ == "__main__":
    sys.exit(main())

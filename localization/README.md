# Translations

Each folder here is a separate **translation mod**. It only contains resources and never code or plugins.

| Folder | Mod name | Contents |
|---|---|---|
| `zh-CN/` | Skyrim Warband - Simplified Chinese | `SKSE/Plugins/SkyrimWarband/lang/zh-CN/` (ui.json, data.json, manifest.json) and `Strings/SkyrimWarband_chinese.*` (generated from `esp/src/plugin.json` at build time) |

Rules:

- English (`data/SKSE/Plugins/SkyrimWarband/lang/en/`) is the base. Every key must exist there first.
- A missing key falls back to English at runtime and is logged as `Missing interface string`.
- Use `{name}` placeholders exactly as they appear in the English text.
- `manifest.json` records the main mod version the translation targets.
- Follow the glossary in `docs/01-需求设计说明书.md` section 4.11.1 for ranks, posts and unit names.

## Workflow (L10N-07, L10N-10)

1. **Add the English text first**: a new key in `data/SKSE/Plugins/SkyrimWarband/lang/en/ui.json` or `data.json` (British spelling), or an `{"en": ...}` text object in `esp/src/plugin.json` / `esp/src/report_lines.json`.
2. **Add the Chinese text in the same change**: the same key in `zh-CN/SKSE/Plugins/SkyrimWarband/lang/zh-CN/ui.json` / `data.json`, or a `"zh"` member next to `"en"`. Keep every `{placeholder}` (`{cn}` may replace `{n}` where the code passes both, e.g. `order.number`).
3. **Text freeze before a release**: run `python tools/l10n/export_pending.py` (`--lang <code>` for other languages). It writes `docs/l10n/pending-<code>.md` (missing texts, placeholder mismatches, extra keys) and exits with 1 while anything is pending. Translate everything listed, then set `targetVersion` in `manifest.json` to the release version and package. Extra keys in `data.json` are normal (names of preset records).
4. **At runtime** the plugin compares the active translation with English after loading (log: `Translation <code>: ...`, up to 20 keys per list; details on the Developer Tools page). If interface strings are missing or `targetVersion` is older than the plugin (or absent), the health banner warns players that the translation is incomplete or outdated; missing texts are shown in English.

## Texts in plan files

Warband plan files (`plans/*.json`, see the main README) carry their own texts: names, titles and biographies are written inline as `{ "en": "...", "zh": "..." }` and are shown in Chinese when the interface language is Chinese. They are not part of `data.json`. To use `plans/prussia.json`, copy it to `Documents/My Games/Skyrim Special Edition/SKSE/SkyrimWarband/plans/`.

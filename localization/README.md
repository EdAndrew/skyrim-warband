# Translations

Each folder here is a separate **translation mod**. It only contains resources and never code or plugins.

| Folder | Mod name | Contents |
|---|---|---|
| `zh-CN/` | Skyrim Warband - Simplified Chinese | `SKSE/Plugins/SkyrimWarband/lang/zh-CN/` (ui.json, data.json, manifest.json); `Strings/SkyrimWarband_chinese.*` will be added once the plugin is localized |

Rules:

- English (`data/SKSE/Plugins/SkyrimWarband/lang/en/`) is the base. Every key must exist there first.
- A missing key falls back to English at runtime and is logged as `Missing interface string`.
- Use `{name}` placeholders exactly as they appear in the English text.
- `manifest.json` records the main mod version the translation targets.
- Follow the glossary in `docs/01-需求设计说明书.md` section 4.11.1 for ranks, posts and unit names.

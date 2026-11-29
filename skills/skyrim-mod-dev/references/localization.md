# Localization

## Three text channels

| Channel | Where | Mechanism |
|---|---|---|
| DLL interface text | Data/SKSE/Plugins/<Mod>/lang/<code>/ui.json | Key lookup; missing key falls back to English and is logged |
| Data text (names, posts, bios) | lang/<code>/data.json keyed by ID (member.<id>.name ...) | Overlay on English fields from the preset JSON |
| Plugin text (dialogue, faction names) | Strings/<Plugin>_<language>.* | Localized plugin (see esp-generation.md) |

- English is the base and ships with the main mod; each other language is a separate translation mod that adds only lang/<code>/ and Strings/<Plugin>_<language>.* (+ manifest.json with target version). No code, no plugin.
- Language selection: "auto" reads sLanguage from Documents/My Games/Skyrim Special Edition/Skyrim.ini (ENGLISH, CHINESE, ...) and maps to codes; users can override in settings; language switch applies to page content live.
- Placeholders "{name}" in both languages; ImGui labels "<text>##<stable id>".
- Glossary: decide translated names of followers from their own translation mods (e.g. Serana 瑟拉娜, Jordis 茱迪丝, Ashe 艾希) and keep them in memory/docs.
- SMF Chinese font: EnableChinese = true.

## Diagnosing untranslated text in a Chinese install

Typical complaint: "Chinese translation installed, but many items, books, NPC names and dialogue options are English."

Cause: the Chinese translation (e.g. Unofficial Chinese Translation for SAE, Nexus 139134) only provides STRINGS for Skyrim.esm, Update, DLCs and CC. Non-localized plugins that override vanilla records (USSEP, Lux, Pandorable's NPCs, Bijin, Last Seed, ...) carry English text inline and win by load order. MO2 priority does not help: there is no file conflict.

Diagnosis: for every visible record, find the last plugin in load order that overrides it and check whether its text is inline English (scripts/restore_vanilla_chinese.py prints per-plugin counts). The mod named "Unofficial ... Translation for SAE" is NOT a USSEP translation - list its Strings folder to confirm.

Fix in this order:
1. Install a dedicated translation for big plugins (USSEP: "Chinese Translation for USSEP <version> By WL", Nexus 139151). The version MUST equal the installed USSEP version (it replaces the whole plugin); verify with scripts/esp_dump.py --compare: same masters, same record set, only text differs.
2. For the rest run scripts/restore_vanilla_chinese.py: copies the Chinese base-game text into fields that are still English in non-localized override plugins, writes patched copies into an MO2 mod ("Chinese Text Restore (auto)") that must have the highest priority. Exclude plugins with dedicated translations (EXCLUDE set). Rerun after updating any of those mods, the base translation, or the load order.
3. Text added by a mod (not in vanilla) cannot be restored; it needs that mod's translation.

Renaming text in a third-party translated plugin (e.g. 攸淇 -> 由希 in a follower's CN plugin): back up, rewrite only FULL/SHRT subrecords, recompress compressed records, keep record count and IDs, verify by re-parsing. Note that reinstalling the mod reverts it.

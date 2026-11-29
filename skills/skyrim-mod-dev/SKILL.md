---
name: skyrim-mod-dev
description: Technical guide for developing Skyrim Special Edition / Anniversary Edition mods with an AI agent - SKSE C++ plugins on CommonLibSSE-NG, SKSE Menu Framework (ImGui) panels, generating ESP/ESL plugins, STRINGS and SEQ files from JSON without Creation Kit, localization (English base + translation mods), Mod Organizer 2 deployment, and in-game verification. This skill should be used when building, debugging or packaging a Skyrim mod, setting up the CommonLibSSE-NG / vcpkg / CMake toolchain, creating or reading .esp/.esm/.esl/.strings/.seq files, adding factions, quests or dialogue to a plugin, writing an SMF menu, diagnosing SKSE plugin load failures, MO2 load order or priority problems, or untranslated text in a Chinese Skyrim install.
agent_created: true
---

# Skyrim Mod Development

## Overview

Proven workflow (Skyrim Warband MVP, 2026-11) for building Skyrim SE/AE mods where the agent writes all code, generates game data files, builds and deploys, and the human only operates GUIs and verifies in game. Core idea: keep everything machine-readable - plugins are generated from JSON, logs and screenshots are read by the agent, binary game files are parsed with the bundled scripts.

## Workflow decision tree

| Task | Read |
|---|---|
| Install / repair toolchain, choose game version, downgrade, Steam pitfalls | references/toolchain.md |
| Write or fix an SKSE DLL (CommonLibSSE-NG, events, forms, factions, threads) | references/skse-plugin.md, template in assets/skse-plugin-template/ |
| Build an in-game panel (F1 Mod Control Panel) | references/smf-ui.md |
| Add factions / quests / dialogue / other data records | references/esp-generation.md, generator in assets/esp-generator/ |
| English base + translation mod, Chinese display, untranslated vanilla text | references/localization.md |
| MO2 deployment, load order, debugging, in-game verification, pitfalls | references/testing-debugging.md |
| Concrete paths of the reference machine | references/environment-example.md |

## Core workflow

1. **Verify the environment first.** Identify game version (SkyrimSE.exe version), SKSE version, Address Library, MO2 instance and profile. Run scripts/skse_dll_info.py on the MO2 mods folder to find SKSE plugins that will not load on this runtime.
2. **Spike risky mechanics before design.** Prove each unknown in game with a minimal test (e.g. runtime faction persistence, dialogue condition on a follower from another mod, localized plugin behaviour). Record results; design only on verified facts.
3. **Layer the C++ code.** Keep a game-independent domain layer (unit tested with Catch2) separate from game adapters (CommonLibSSE-NG) and UI (SMF). Put all data in JSON.
4. **Generate the plugin, do not hand-edit it.** Describe records in JSON and generate ESP + SEQ + STRINGS with assets/esp-generator/build_esp.py. Use Creation Kit only to make a specimen of a new record type, then extend the generator (see references/esp-generation.md).
5. **Build = deploy.** CMake post-build copies DLL, data, generated ESP and translation files into MO2 mod folders on every build (use a separate always-run target so data-only changes deploy too).
6. **Close the loop with machine-readable evidence.** After the human restarts the game, read the plugin log, skse64.log and Steam F12 screenshots; parse generated files with scripts/esp_dump.py and scripts/strings_tool.py.
7. **Commit small, document every finding** (spike record, design, acceptance checklist, retrospective).

## Hard rules

- Start the game, CK and xEdit only from MO2. Launching CK from Steam can run the install script and reset SkyrimPrefs.ini.
- Never put loader DLLs (winhttp.dll, d3d*.dll) in the game root without checking whether SkyrimSE.exe imports them.
- Check "supported runtime" before downloading any SKSE plugin; verify after install with scripts/skse_dll_info.py, not by file name.
- MO2: higher Priority number (lower in the left list) wins; modlist.txt order is the reverse of the UI. Plugins need both the mod checkbox (left) and the plugin checkbox (right, "*" in plugins.txt).
- Never hard-code FormIDs from CK; look forms up by plugin name + local ID or EditorID via a generated forms map.
- Dialogue INFOs in one topic must be chained through PNAM, otherwise response order is undefined.
- Localized plugins show LOOKUP FAILED when the current language's STRINGS file is missing: ship English copies under all 9 language names.
- Faction changes written into NPC base forms are overwritten when a save loads: re-apply on kDataLoaded, kPostLoadGame and kNewGame.
- Touch game objects only on the main thread (SKSE TaskInterface); the SMF render callback reads snapshots only.
- Back up any third-party file before editing it (e.g. E:\Skyrim_Backup\<name>_<date>\).

## Bundled resources

- scripts/skyrim_common.py - shared parser (MO2 virtual file lookup, plugin records, STRINGS read/write); imported by the other scripts.
- scripts/skse_dll_info.py - list SKSE DLLs of enabled MO2 mods with their declared runtime compatibility.
- scripts/esp_dump.py - dump records/subrecords of any plugin, resolve localized strings, decode CTDA conditions.
- scripts/strings_tool.py - read, write and diff .STRINGS / .DLSTRINGS / .ILSTRINGS.
- scripts/find_followers.py - scan enabled plugins for recruitable / unique female NPCs (follower inventory).
- scripts/restore_vanilla_chinese.py - patch non-localized override plugins back to the Chinese base-game text.
- assets/esp-generator/ - build_esp.py + example plugin.json (factions, start-game quest, topic, conditioned responses).
- assets/skse-plugin-template/ - CMake/vcpkg/CommonLibSSE-NG/SMF project skeleton with MO2 deploy.
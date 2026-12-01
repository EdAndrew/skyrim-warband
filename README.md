# Skyrim Warband

An SKSE plugin for Skyrim Special Edition / Anniversary Edition that organises your followers into a **warband** - the *Prussia* - with units, posts, ranks, numbered orders and in-character dialogue.

> Status: **v0.2.0** - organisation chart, roster, in-game personnel and ranks with numbered orders saved per save game, follower candidates and warband dialogue. Released on GitHub only for now.

## Features

- **Organisation chart** (F1 > Skyrim Warband): units, posts, holders, vacancies and an "Unassigned" list. Only members who have joined appear in it.
- **Roster**: sortable by rank (etiquette order), unit and name; searchable.
- **Profiles**: post, rank with badge, status, location, live health and combat state for nearby members, portrait (or placeholder), post and rank history.
- **Personnel and ranks in game**: assign / transfer, leave post, enlist, discharge, set any rank. Every change is a **numbered order** with a confirmation dialogue and an on-screen notification; all orders are listed on the **Orders** page.
- **Saved per save game** (SKSE co-save). The default preset is the starting point of every save.
- **Candidates**: followers and NPCs added by mods (or all named NPCs) with English search and the NPC under your crosshair - enlist anyone with one click.
- **Dialogue**: "[Warband] Report your post." - a post introduction for the member's current post, followed by her personal line. Optional unvoiced greetings by rank (off by default).
- **Regulations of the Prussia**: an in-world book, available from the Orders page.
- **Localisation**: English base; Simplified Chinese as a separate translation mod, with a completeness check.

The default preset is a blank warband on the **generic structure** (High Command; Administrative Council with General Staff, Personnel, Chancery, Quartermaster, Intelligence and Infirmary; 1st and 2nd Regiment with three 3-member squads each - guard and squad leader, archer, battle mage; Allied Detachment; Reserve) with the Commander as its only member. Recruit followers from the Candidates page, or import a warband plan.

## Warband plans

A plan file (JSON, format `skyrim-warband-plan`) can change the structure and add **planned members**: who they are (NPC forms, names and biographies in English and Chinese), the post planned for them and their initial rank. Planned members have not joined yet: they are listed on the Candidates page and take up their planned post when they are enlisted (if it is vacant). Members already in the warband are never changed by an import.

1. Copy the plan file into `Documents/My Games/Skyrim Special Edition/SKSE/SkyrimWarband/plans/` (create the folder).
2. In game: F1 > Skyrim Warband > Settings > "Import a warband plan", choose the file, Import. The import is recorded as one numbered order.
3. Optional: Settings > "Enlist planned members when they follow you" enlists a planned member as soon as she becomes your follower.

`plans/prussia.json` in this repository is the author's own warband (*the Prussia*: 25 followers from various mods). Members whose mods are not installed are shown as "Not installed" and do nothing else. Saves made with v0.2 are migrated to the generic structure when they are loaded (one order lists the members who lost a removed post); import the Prussia plan afterwards to plan the others again.

## Requirements

| Requirement | Notes |
|---|---|
| Skyrim SE/AE 1.6.1170 | The DLL uses Address Library and should work on other SE/AE runtimes, but only 1.6.1170 is tested |
| SKSE64 | 2.2.6 for 1.6.1170 |
| Address Library for SKSE Plugins | All-in-one package |
| SKSE Menu Framework | 3.x (panel opens with F1) |
| Fuz Ro D-oh | Recommended: unvoiced dialogue lines otherwise disappear too quickly |

## Installation (Mod Organizer 2)

1. Install SkyrimWarband-0.2.0.zip with "Install a new mod from an archive".
2. For Chinese: also install SkyrimWarband-zh-CN-0.2.0.zip and place it **below** the main mod (higher priority). Set EnableChinese = true in SKSEMenuFramework.ini.
3. Enable SkyrimWarband.esp (ESL-flagged, needs only Skyrim.esm).
4. In game, press F1 and open "Skyrim Warband".

Portraits: put square images named <member id>.png or .svg into Data/Interface/SkyrimWarband/portraits/ (any MO2 mod) and restart the game.

Uninstalling is safe: factions are applied at runtime and the warband data in the SKSE co-save is ignored when the mod is missing. Export the organisation first (Settings) if you want to keep it.

## Building

Tools: Visual Studio Build Tools (MSVC, Windows SDK), CMake 3.25+, Ninja, vcpkg, Python 3, CLion or Visual Studio.

| Variable | Value |
|---|---|
| VCPKG_ROOT | vcpkg checkout |
| COMMONLIB_SSE_FOLDER | CommonLibSSE-NG checkout (alandtse/CommonLibVR, branch ng) |
| SKYRIM_MODS_FOLDER | Optional. MO2 mods folder; builds are deployed to "Skyrim Warband" and "Skyrim Warband - Simplified Chinese" |

~~~bat
cmake --preset release
cmake --build build/release
python tools/l10n/export_pending.py   # text freeze check before a release
python tools/package.py               # builds dist/*.zip from build/release
~~~

SkyrimWarband.esp, its SEQ file and all STRINGS files are generated from esp/src/plugin.json by tools/esp/build_esp.py - no Creation Kit needed. The report dialogue is generated by tools/esp/gen_report_dialogue.py from esp/src/report_lines.json.

## Repository layout

~~~
src/            plugin sources (core, l10n, domain, data, game, ui)
tests/          Catch2 unit tests (domain + data, no game needed)
data/           files shipped with the main mod (English base, default preset)
localization/   translation mods (zh-CN)
esp/src/        plugin source (JSON) for the generated ESP
tools/          ESP generator, packaging, localisation tools
skills/         skyrim-mod-dev: technical guide for AI agents
docs/           requirements, plans, designs and retrospectives (Chinese)
~~~

## Credits

- [CommonLibSSE-NG](https://github.com/alandtse/CommonLibVR) (MIT)
- [SKSE Menu Framework](https://github.com/QTR-Modding/SKSE-Menu-Framework-3) by Thiago099 / QTR-Modding - header in include/SKSEMenuFramework.h
- [nlohmann/json](https://github.com/nlohmann/json), [spdlog](https://github.com/gabime/spdlog), [Catch2](https://github.com/catchorg/Catch2)
- Follower mods referenced by the default preset belong to their authors; this mod does not include any of their files.

## License

Not yet decided. All rights reserved until a license is chosen.
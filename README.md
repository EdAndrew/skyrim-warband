# Skyrim Warband

An SKSE plugin for Skyrim Special Edition / Anniversary Edition that organises your followers into a **warband** - the *Skyrim Warband* - with units, posts, ranks, numbered orders and in-character dialogue.

> Status: **v0.3.3** - organisation chart, roster, in-game personnel and ranks with numbered orders saved per save game, enlistment by invitation in conversation, warband dialogue, an intelligence officer whose five-layer briefing picks a category from real game state, and a member sheet with level, attributes, skills, perks, spells and an inferred class. Released on GitHub only for now.
>
> **Upgrading from 0.2.0:** saves are converted when loaded (thirteen ranks become nine) and cannot be read by 0.2.0 afterwards - back them up first. See the changelog.
>
> **Upgrading from 0.3.1 / 0.3.2:** install 0.3.3 over it, main mod and translation as a pair. No save migration is needed.
>
> **Version note / 版本说明:** 0.31.0 是 0.3.1 的版本号误写，属同一版本，存档通用，已安装者无需重装；主 MOD 与简中翻译包请成对安装（0.3.1 按数值段比较会低于 0.31.0）。In English: 0.31.0 was a mis-typed version number for this same 0.3.1 release, so saves are compatible and already-installed users need not reinstall; install the main mod and the Simplified Chinese translation as a pair, and note that 0.3.1 compares lower than 0.31.0 when version numbers are compared segment by segment. 0.3.3 is a normal increment and ranks above 0.3.2, 0.3.1 and 0.31.0.

## Features

- **Organisation chart** (F1 > Skyrim Warband): units, posts, holders, vacancies and an "Unassigned" list. Only members who have joined appear in it.
- **Roster**: sortable by rank (etiquette order), unit and name; searchable.
- **Profiles**: post, rank with badge, status, location, live health and combat state for nearby members, portrait (or placeholder), post and rank history.
- **Personnel and ranks in game**: assign / transfer, leave post, discharge, set any of the nine ranks. Every change is a **numbered order** with a confirmation dialogue and an on-screen notification; all orders are listed on the **Orders** page.
- **Saved per save game** (SKSE co-save). The default preset is the starting point of every save.
- **Enlistment in conversation**: make an NPC your follower the usual way (hire, or ask her to follow), then choose "[Warband] Join my warband?". She has to agree; there is no enlist button. A member who is charged again to follow you gets the fee refunded (Settings).
- **Advanced mode** (Settings, off by default): shows the **Candidates** page - followers and NPCs added by mods, with English search and the NPC under your crosshair - for one-click enlistment, as a cheat tool.
- **Dialogue**: "Report your post." - a post introduction for the member's current post, followed by her personal line. Optional unvoiced greetings by rank (off by default).
- **Member sheet**: select a member in the roster and open "Attributes and abilities" (collapsed by default) for her level, attributes, skills, perks, spells, powers, abilities and shouts, with hover details and the plugin each entry comes from. It copes with perk and magic overhauls and can hide mods' internal helper entries. A read-only **class** (for example *pyromancer*, *sword-and-shield fighter*, *hunter*, *archmage*) is inferred in layers from skills, perks and spells; the rules are data in `classes.json`.
- **Intelligence officer**: ask the officer on duty "Any news?" for a five-layer briefing whose category comes from real game state - nearby undiscovered places, bounties, weather, civil war, recent orders, station status, recruit suggestions and quests. Layer 2 speaks a category-level line; exact figures go to the log. The lead topic never repeats within three briefings, P0 items rotate in by weight, and each follower has her own voice. The topic disappears when the post is vacant.
- **Regulations of the Skyrim Warband**: an in-world book, available from the Orders page.
- **Localisation**: English base; Simplified Chinese as a separate translation mod, with a completeness check.

The default preset is a blank warband on the **generic structure** (Headquarters; the Stewardry with the War Room, the Office of Personnel, the Chancery, the Commissary, the Intelligence Office and the Infirmary; 1st and 2nd Company with three 3-member squads each - shieldguard and squad leader, ranged, battlemage; Allied Detachment; Reserve) with the Captain as its only member. Invite followers in conversation, or import a warband plan.

## Warband plans

A plan file (JSON, format `skyrim-warband-plan`) can change the structure and add **planned members**: who they are (NPC forms, names and biographies in English and Chinese), the post planned for them and their initial rank. Planned members have not joined yet: they take up their planned post when they join in conversation (if it is vacant). Members already in the warband are never changed by an import.

1. Copy the plan file into `Documents/My Games/Skyrim Special Edition/SKSE/SkyrimWarband/plans/` (create the folder).
2. In game: F1 > Skyrim Warband > Settings > "Import a warband plan", choose the file, Import. The import is recorded as one numbered order.

`plans/prussia.json` in this repository is the author's own warband (25 followers from various mods; the author calls it *the Prussia*). Members whose mods are not installed are shown as "Not installed" and do nothing else. Saves made with v0.2 are migrated when they are loaded: the structure becomes the generic one (one order lists the members who lost a removed post), ranks are converted to the nine-rank ladder; import the plan afterwards to plan the others again.

## Requirements

| Requirement | Notes |
|---|---|
| Skyrim SE/AE 1.6.1170 | The DLL uses Address Library and should work on other SE/AE runtimes, but only 1.6.1170 is tested |
| SKSE64 | 2.2.6 for 1.6.1170 |
| Address Library for SKSE Plugins | All-in-one package |
| SKSE Menu Framework | 3.x (panel opens with F1) |
| Fuz Ro D-oh | Recommended: unvoiced dialogue lines otherwise disappear too quickly |

## Installation (Mod Organizer 2)

1. Install SkyrimWarband-0.3.3.zip with "Install a new mod from an archive".
2. For Chinese: also install SkyrimWarband-zh-CN-0.3.3.zip and place it **below** the main mod (higher priority). Set EnableChinese = true in SKSEMenuFramework.ini. Install both archives as a pair; 0.3.1 and the mis-typed 0.31.0 are the same earlier release.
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
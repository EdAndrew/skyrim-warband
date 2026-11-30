# Changelog

## 0.1.0 - 2026-11-30 (MVP)

First playable version. Released on GitHub only.

### Added
- F1 panel (SKSE Menu Framework): Organisation chart, Roster, Overview and Settings pages.
- Organisation chart with appointment marks, each unit's own headcount and "designate N", vacancies, absent departments and rank-fit warnings.
- Roster sortable by rank (etiquette order), unit and name; search; "Not installed (Nexus id)" status.
- Profiles with posts, establishment rank range, rank badge and category, track, location, source plugin, biography and notes.
- Independent post and rank systems; three rank title schemes (modern, Imperial Legion, Prussian).
- Default preset: 26 members, 15 units, 35 posts (17 in post, 9 designated or in the reserve).
- SkyrimWarband.esp (ESL, localized, master: Skyrim.esm only): warband factions, identity factions and the "[Warband] Report your post." topic with 11 personal and 3 generic responses.
- Runtime faction sync into NPC base forms on data load, save load and new game.
- Health checks: plugin not enabled, Fuz Ro D-oh missing, members not installed, configuration errors, SMF Chinese font.
- English base text; Simplified Chinese translation mod (interface, data, dialogue).
- Settings: interface language (follow the game or manual), rank title scheme, verbose logging.

### Known limitations
- Read-only: appointments, promotions and enlistment in game arrive in v0.2.
- Dialogue lines are unvoiced (Fuz Ro D-oh recommended).
- Menu names in the left panel change language only after a restart.

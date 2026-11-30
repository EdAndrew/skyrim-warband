# Changelog

## 0.2.0 - 2026-12-01

Personnel and ranks become dynamic. Released on GitHub only.

### Added
- **Warband data per save game** (SKSE co-save): the preset is the starting point, every change lives in the save. Saves made before installing are set up from the preset as Order No. 1.
- **Orders**: every change is a numbered order (Order No. 1, 2, ...) with a confirmation dialogue and an on-screen notification. New **Orders** page; post and rank history in each profile.
- **Personnel in game**: assign / transfer, leave post (unassigned), enlist, discharge. One post per member; members who have not joined yet can hold a post ("not arrived"). "Unassigned" list in the organisation chart.
- **Ranks in game**: set any rank, up or down, or remove it. The supreme rank is the Commander's.
- **Dialogue follows the post**: the report is a two-part reply - a post introduction for the current post, followed by the member's personal line.
- **Candidates** page: followers and NPCs added by mods (or all named NPCs), English and in-game-language search, crosshair target; one-click enlistment of new members.
- **Regulations of the Prussia**: a 17-page in-world book, available from the Orders page.
- Profile portraits (Interface/SkyrimWarband/portraits/<member id>.png or .svg) with a placeholder, live health bar and combat state for nearby members.
- Optional unvoiced greetings by rank tier (off by default; Settings).
- Serana's line while she has not joined.
- Settings: export the organisation, merge new preset members.
- Translation completeness check (warns about missing or outdated translations); tools/l10n/export_pending.py for the text freeze.

### Changed
- Simplified personnel model: no appointment modes, concurrent posts, establishment rank ranges or promotion rules. Posts and ranks are independent labels.
- Default preset 0.2.0: one post per member; President of the Council and Regiment Commander vacant (under the Commander).

### Upgrading from 0.1.0
Install over 0.1.0 (main mod and translation). No data from 0.1.0 needs migrating: on the first load each save is set up from the preset.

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
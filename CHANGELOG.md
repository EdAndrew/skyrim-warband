# Changelog

## 0.3.3 - 2027-01-01

Member sheet: what each follower is made of - level, attributes, skills, perks, spells - and what she is best at.

### Added
- **"Attributes and abilities" section** on the Roster page, under the member's profile. It only appears once you have selected a member and is **collapsed by default**; while collapsed nothing is read from the game. It shows only what the profile above does not: level, race and sex, health / magicka / stamina, carry weight, armor rating, the six resistances, all 18 skills (with temporary bonuses in green and penalties in red), perks, spells, powers, abilities and shouts. The Commander's sheet is not provided in this version.
- **Hover details** on every perk, spell, power, ability, shout and number: what it does (the game's own description, or built from the spell's effects with the real magnitude and duration when it has none), skill tree, level requirement, rank, magicka cost and **the plugin it comes from**. Plugin names are shown only in these tooltips, never on the page.
- **Works with perk and magic overhauls.** Perks outside the vanilla skill trees are gathered into one trailing group, kept together by the mod that brought them. Spells, powers and abilities are three separate lists. Duplicates are merged, and abilities that a perk of the same name brings along are folded away by default.
- **Hide internal helpers switch** (on by default, saved): mods add controller / monitor / registration entries that only they use. They are hidden and counted; the list of keywords lives in `sheet_internal.json` and can be extended without rebuilding.
- **Class inference** (read-only, shown only in the sheet): a label for what a follower is good at, worked out from her skills, perks and known spells. It works in layers - system, route, branch - and stays on the upper layer when the evidence is balanced: a destruction mage with evenly spread elements is a *destruction mage*, one with clearly more fire perks is a *pyromancer*, and two evenly matched schools give a composite such as *illusion-destruction mage*. Strong craft skills (smithing, alchemy, enchanting, speech) far above her combat skills name her as an artisan or silver tongue; one-handed plus archery makes a hunter; mastering most schools makes an archmage. Hover the class to see why, the three nearest routes and how close they were. Young followers with no trained skill are simply adventurers. No equipment is used.
- **Everything about classes is data** (`classes.json`): systems, routes, branches, hybrids, top titles, perk tags and thresholds can be changed or extended without rebuilding. A built-in copy is used when the file is missing or invalid.
- Developer tools: `DUMP sheet` and `DUMP classes` read a member or the whole roster once and log what they found. Available only when `devTools` is on.

### Changed
- Spell element and purpose (fire, frost, shock, healing, undead, daedra) are taken from the spell's own effect data rather than from names, so they hold for any mod and any language.
- Perk, spell and skill names follow the **game's** language, not the interface language: a Chinese interface on an English game shows English perk names. Names that a mod ships only in English cannot be translated.

### Removed
- **The event-listener developer probes** (S-31 topic, S-32 gold, S-33 menu, S-35 discovery, S-36 counting). They listened to dialogue events on the engine's dialogue threads, read engine dialogue state there and wrote one log line per event - about 15 lines a second, 99.6% of a 45-minute log. They had no use left. The button-driven `DUMP` probes remain. A shipped build never installed them (they needed `devTools`), but a freeze report on a `devTools` build led to a full review: no deadlock was found in the plugin's three unrelated locks, the cause of that freeze is **not determined**, and two tests now keep event listeners to plain values.
- Dialogue and fee-refund listeners were checked and left as they are.

### Upgrading from 0.3.2
- Install both the main mod and the Simplified Chinese translation as a pair. No save migration is needed: nothing in the sheet or the class label is saved, and the co-save schema is unchanged (4).
- New setting `hideInternalAbilities` (default on). New data files `classes.json` and `sheet_internal.json`.

## 0.3.2 - 2026-12-05

The intelligence officer: a five-layer briefing whose category is chosen from real game state, spoken in the voice of whoever holds the post.

### Added
- **"Any news?" dialogue** with the intelligence officer on duty: report line, 1-2 pieces of intelligence, situation, personal voice and a short closing line. The topic disappears when the post is vacant.
- **Nine intelligence providers**: undiscovered places, bounties, weather/time, civil war, recent orders, station status, recruit suggestions, main quest and guild quests. When a data source is unreadable the provider stays silent instead of inventing values.
- **Topic-level anti-repeat**: the lead topic of the last three briefings cannot come back, and the immediately previous topic is never replayed while another exists; exact lines also have a twelve-line memory (at most six briefings) and a game-day cooldown.
- **Priority-weighted arbitration** (P0 5 / P1 4 / P2 3 / P3 1), by band rather than by line count, so several establishment gaps cannot crowd out other news.
- **A distinct voice for each of twelve followers** (Serana, Recorder, Aniya, Sofia, Ashe, Lydia, Neisa, Aphrodelyn, Onean, Auri, Altair, Yuki), chosen by the identity of the current intelligence officer; unknown identities use a generic line.
- Optional `intelHistory` in the co-save: recent lines, last topics, cooldown days and briefing count. Saves keep schema version 4 and older saves decode with defaults.

### Changed
- P0 items (lost station markers, serious establishment gaps) are now high-weight candidates in the rotation rather than unconditional mandatory reports that repeated every briefing.
- Removed the follow-up "Ask a follow-up" step and the duplicate HUD notice; the five-layer dialogue now ends after its closing line.
- Removed `[Warband]` / `【战团】` prefixes from dialogue prompts, and replaced the out-of-world "main quest" wording with an in-world prophecy line.
- Subtitles are selected by ESP globals (`SW_IntelSelect`, `SW_IntelPersona`) instead of runtime text patching, avoiding the engine's dialogue caches entirely. Layer 2 speaks a category-level line; exact numbers and names are formatted for the log only. Dynamic value subtitles are planned for 0.3.3.

### Upgrading from 0.3.1
- Install both the main mod and the Simplified Chinese translation as a pair. No save migration is needed: `intelHistory` is an optional field and schema 4 is unchanged.

## 0.3.1 - 2026-12-04

Narrative enlistment and the warband's own names. First release of the narrative theme.

> 版本说明：0.31.0 是 0.3.1 的版本号误写，属同一版本，存档通用，已安装者无需重装；主 MOD 与简中翻译包请成对安装（0.3.1 按数值段比较会低于 0.31.0）。

### Added
- **Enlistment in conversation**: a follower who is not yet in the warband gets the topic "[Warband] Join my warband?". Choosing it enlists her (a numbered order, an on-screen notice, and she takes up her planned post). The topic is only offered to people who are following you; dogs, horses and summons never see it.
- **Fee refund**: a member who is charged again to follow you (paid mercenaries such as Jenassa, once the vanilla grace period after a dismissal has passed) gets the fee back, with a notice. Purchases, meals and training are never refunded; discharged NPCs pay the normal price. Setting: "Refund members' re-hire fees" (on by default).
- **Advanced mode** (Settings, off by default): shows the Candidates page with one-click enlistment, as a cheat tool. Takes effect at once, no restart.
- Orders now say how a member came in: "joins the warband at the Captain's invitation" or "is enlisted through Advanced mode".
- New members enlisted in conversation get their English name (base-game NPCs) and an ASCII id; the in-game name is used for the Chinese interface.

### Changed
- **The warband has its own names** (Skyrim Warband, not the Prussia): Headquarters, the Stewardry, the War Room, the Office of Personnel, the Chancery, the Commissary, the Intelligence Office, the Infirmary; 1st and 2nd Company; posts Captain, Steward, Master of Plans, Personnel / Commissary / Intelligence Officer, Chief Healer, Company Commander, Shieldguard, Ranged, Battlemage. Dialogue, the regulations book and all interface texts follow. Unit, post and rank ids are unchanged.
- **Nine ranks instead of thirteen**: Guard, Senior Guard, Guard Captain, Warden, Centurion, Commander, Marshal, Lieutenant, Captain, in five categories (Enlisted, NCO, Officer, Senior officer, Supreme). The three rank title schemes (modern / Legion / Prussian) are gone; there is one set of titles.
- Greetings by rank tier use the new ladder (ranks 1-4, 5-6, 7-9).
- Enlisting is no longer a button on profiles or the planned-members list: invite her in conversation, or use Advanced mode.

### Removed
- "Enlist planned members when they follow you" and its background check (it contradicted "the member has to agree").
- The v0.2 technical spike page and its code.

### Upgrading from 0.2.0
- **Saves are upgraded when loaded and cannot be read by 0.2.0 afterwards.** Keep a backup of your saves before installing. On the first load every rank is converted to the nine-rank ladder (dates are kept), unit and post names follow the new names, and one order records the change.
- Rank conversion: 13 -> 9, 12 -> 8, 11 and 10 -> 7, 9 -> 6, 8 -> 5, 7 -> 4, 6 and 5 -> 3, 4 and 3 -> 2, 2 and 1 -> 1.
- Warband plan files: format 2. Version 1 files still import and their ranks are converted. `plans/prussia.json` is updated.
- The Chinese translation mod must be updated to 0.3.1 together with the main mod.
- Setting `rankScheme` and `recruitOnFollow` are ignored; new settings `advancedMode` and `feeWaiver`.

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
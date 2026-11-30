# Generating plugins without Creation Kit

## Contents
1. Method (specimen -> spec -> generator -> regression)
2. File format essentials
3. Record layouts verified against CK 1.6.1378.1
4. Localization, SEQ, ESL
5. Pitfalls
6. When to still use CK

## 1. Method

1. Find the record type in a CK-made plugin already on disk (Skyrim.esm, DLCs, CK-made mods) - usually enough. Only if no example exists, build in CK the smallest plugin that contains the new record type with every field to be used (one faction, one quest, one topic, one response with one condition...). Save to a dev MO2 mod. This is the specimen.
2. Dump it with scripts/esp_dump.py --raw: header (TES4/HEDR/MAST/INTV), group layout, subrecord order, version-control stamp, form version.
3. Implement the record in the generator (assets/esp-generator/build_esp.py) from a JSON description (esp/src/plugin.json).
4. Regression: regenerate the specimen with the generator and compare field by field (scripts/esp_dump.py --compare a.esp b.esp). Only computed counters may differ.
5. In-game test, then commit the JSON and generator; never commit hand-edited binaries as the source of truth.

Benefits: plugin content is reviewable text, diffs and rollbacks work, FormIDs are stable, English and Chinese text live in one file, no CK/xTranslator/SEQ steps.

## 2. File format essentials

- Record header 24 bytes: type(4) size(4) flags(4) formID(4) vc(4) formVersion(2) unknown(2). Form version 44 for SE; vc stamp written by CK 0x357D.
- Group header 24 bytes: "GRUP" size(incl. header) label(4) type(4) stamp(4) unknown(4). Top groups type 0 label = record type; topic children group type 7 label = DIAL formID.
- Subrecord: type(4) size(2) data. Size > 0xFFFF uses a preceding XXXX subrecord with a 4-byte size.
- Compressed record (flag 0x40000): data = uint32 decompressed size + zlib stream.
- FormID high byte = master index in this plugin's MAST list; index == len(MAST) means the plugin's own record.
- TES4 flags: 0x1 ESM, 0x80 localized, 0x200 light (ESL). HEDR = float version 1.71, uint32 record count, uint32 next object ID.
- ESL: own FormIDs must be 0x800-0xFFF.

## 3. Record layouts (verified)

FACT: EDID, FULL (lstring id if localized), DATA uint32 flags, CRVA 20 bytes (01 01 + 18 zero), optional RNAM/MNAM/FNAM rank entries, VENV 12 zero bytes.

QUST (start game enabled dialogue quest): EDID, FULL, DNAM = uint16 flags 0x0101 (value copied from a CK specimen with only Start Game Enabled checked), uint8 priority, uint8 0x81, 4 bytes 0, uint32 0; NEXT empty; ANAM uint32 0.

DLBR (branch): EDID, QNAM quest, TNAM uint32 0, DNAM uint32 1 (top-level), SNAM starting topic.

DIAL (topic): EDID, FULL (player prompt), PNAM float 50.0, BNAM branch, QNAM quest, DATA uint32 0, SNAM "CUST", TIFC uint32 info count; followed by GRUP type 7 with the INFOs.

INFO (response): ENAM uint32 0, PNAM previous INFO formID (chain!), CNAM 1 byte 0, TRDT 24 bytes (emotion type, emotion value 50, 4 unused, response number 1, 3 unused, sound 0, flags 1, 3 unused), NAM1 response text, NAM2 "\0", NAM3 "\0", then CTDA conditions.

CTDA (32 bytes): uint8 (operator<<5 | flags), 3 unused, float comparison value, uint16 function index, 2 unused, uint32 param1, uint32 param2, uint32 runOn (0 subject), uint32 reference, int32 param3 (-1). Flags: 0x01 OR with the next condition, 0x04 "use global" (the value field is a GLOB form ID instead of a float). Functions: GetInFaction 71, GetFactionRank 73, GetGlobalValue 74 (param1 = GLOB), GetRandomPercent 77 (no param). Operators: 0 ==, 1 !=, 2 >, 3 >=, 4 <, 5 <=. Consecutive CTDAs are AND.

GLOB: EDID, FNAM 1 byte type ('s' short, 'l' long, 'f' float), FLTV float value (stored as float for every type). Record flag 0x40 = constant.

BOOK: EDID, OBND 12 zero bytes, FULL (STRINGS), MODL model path (e.g. Clutter\Books\BasicBook07.nif), optional MODT texture hashes, DESC book text (DLSTRINGS when localized, HTML-like markup), KSIZ/KWDA keywords (VendorItemBook Skyrim.esm 0x0937A2), DATA 16 bytes (uint8 flags: 0x01 teaches skill, 0x04 teaches spell, 0x10 cannot be taken; 3 unused; uint32 skill/spell (0xFFFFFFFF none); uint32 value; float weight), **INAM inventory art (required)**, CNAM item-card description (0 = none). INAM points to the high-poly STAT shown when the book is opened (BasicBook07.nif -> Skyrim.esm 0x015417 HighPolyBasicBook07, Note02.nif -> 0x01541B). A book without INAM can be picked up but **crashes the game in BookMenu (null pointer) when read** - found in spike S-13. Copy MODL + MODT + INAM as a set from a vanilla book.

Hello / Goodbye / Idle topics: DIAL without FULL and without BNAM (no branch), DATA = 00 07 4F 00 for Hello (category 7 = misc, subtype 0x4F as written by the SE CK; vanilla Skyrim.esm uses 0x49), SNAM 'HELO' / 'GBYE' (0x4E) / 'IDLE' (0x5E). The engine picks Hello lines when an NPC greets the player; gate them with GetRandomPercent < global and set INFO flag random (ENAM 0x02). INFO ENAM flags: 0x01 goodbye, 0x02 random, 0x04 say once, 0x20 random end, 0x40 invisible continue.

Two-part replies (e.g. part 1 chosen by one condition set, part 2 by another): give the part-1 INFOs flag invisibleContinue and a TCLT (linked topic) subrecord right after CNAM, pointing to a second custom topic in the same branch (BNAM = same DLBR, no DLBR of its own). The engine plays the linked topic's first matching INFO without showing a menu. Layout verified against Aniya Follower.esp (SE CK). Generator: response field linkTo + flags ["invisibleContinue"], topic field branchRef.

These layouts were taken from CK-made records already on disk (Skyrim.esm, CK-made follower mods such as Follower Neisa.esp) instead of a new CK specimen - any CK-made plugin is a valid specimen.

SEQ file (Data/SEQ/<Plugin>.seq): array of uint32 formIDs of start-game-enabled quests that contain dialogue. Generate it whenever such a quest is added or removed.

## 4. Localization

- Localized plugin: FULL/DESC/NAM1/etc. hold uint32 string IDs; text lives in Strings/<Plugin>_<language>.STRINGS (names), .DLSTRINGS (descriptions, books), .ILSTRINGS (dialogue NAM1). Format: uint32 count, uint32 dataSize, count*(uint32 id, uint32 offset), then data; STRINGS entries are zero-terminated, DL/IL entries are uint32 length + text incl. terminator. UTF-8 for SE.
- Ship English text under all 9 names: english, chinese, french, german, italian, japanese, polish, russian, spanish. A missing language file shows "..." / LOOKUP FAILED.
- Translation mod: only <Plugin>_chinese.* (same IDs), higher MO2 priority than the main mod.
- The generator builds both from one JSON (en + zh fields) so IDs always match.

## 5. Pitfalls

| Symptom | Cause | Fix |
|---|---|---|
| Every NPC speaks the last/generic response | All INFO PNAM = 0, engine has no order | Chain PNAM: each INFO points to the previous one; specific responses first, generic fallbacks last |
| Dialogue topic missing on existing saves | Start-game quest without SEQ, or quest not running | Ship SEQ; check with console sqv <QuestEditorID> |
| FormIDs differ from expectations | CK allocates from its own counter (0xD62 seen) | Fix IDs in JSON; resolve at runtime through an exported forms map (EditorID -> local ID) |
| Same-name test plugin still active | Dev mod not disabled | Disable dev mods before testing generated output |
| Unvoiced lines flash by | No audio | Require Fuz Ro D-oh (version matching runtime) |
| Crash when reading a generated book (BookMenu, read of 0x0) | BOOK without INAM inventory art | Always write MODL + MODT + INAM copied from a vanilla book |
| Unvoiced Hello lines feel out of place | Greetings play as silent subtitles | Ship Hello topics disabled (chance global = 0) until voiced lines exist |

## 6. When CK is still needed

Use CK (then optionally import the result as a specimen) for: cells and placed references, navmesh, scenes (SCEN) with timing, packages tuned visually, lip sync. Generate everything that is plain data: factions, quests, topics, responses, conditions, globals, messages, books, keywords, form lists.
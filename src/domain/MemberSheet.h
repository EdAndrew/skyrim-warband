#pragma once

// 0.3.3 member sheet: personal data the roster page does not show yet (level, attributes, skills,
// perks, spells). Pure data and presentation helpers on purpose - the unit-test target only links
// src/domain + src/data, so everything that reads game objects lives in game/MemberSheetReader.
// Name, post, rank and status are NOT part of the sheet: the roster profile already shows them.

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace SW::Domain
{
    // Where the numbers came from. Never invented: when nothing could be read the sheet is Unavailable.
    enum class SheetSource
    {
        Unavailable,   // nothing readable
        BaseOnly,      // only the NPC record (no actor): skills / level base values, no live modifiers
        Cached,        // last successful live observation, older than this refresh
        Live,          // read from a live actor in this refresh
    };

    // One attribute / skill value. known=false renders as "-"; it must never default to 0.
    struct StatValue
    {
        float current{ 0.0f };     // includes temporary modifiers
        float permanent{ 0.0f };   // permanent value (training, enchantments, perks)
        float base{ 0.0f };        // record value
        bool  known{ false };
    };

    constexpr int kSkillCount = 18;

    // Stable skill index = TESNPC::Skills order (not the ActorValue number).
    enum class SkillGroup { Combat, Stealth, Magic };

    [[nodiscard]] SkillGroup      SkillGroupOf(int a_skill);                 // 0..5 combat, 6..11 stealth, 12..17 magic
    [[nodiscard]] std::string_view SkillKey(int a_skill);                    // "oneHanded", "restoration", ...

    struct SkillEntry
    {
        int         skill{ 0 };        // 0..17
        std::string name;              // game-localized name
        StatValue   value;
    };

    struct PerkEntry
    {
        std::string name;
        std::string description;       // game text as the perk menu shows it, may be empty (many mod perks have none)
        std::string source;            // plugin that defines the perk, e.g. "Skyrim.esm"; empty = unknown
        std::string editorId;          // may be empty: only used to tag the perk for the class inference
        std::vector<std::string> tags; // class-inference tags (fire, dualWield, ...), set by TagsForPerk
        bool        internal{ false }; // a mod's helper perk (see IsInternalName); can be hidden on the page
        std::string tree;              // game-localized skill name, empty = not in a skill tree
        int         treeSkill{ -1 };   // 0..17, -1 = other
        int         requiredLevel{ 0 };
        int         rank{ 1 };
        int         numRanks{ 1 };
    };

    enum class SpellKind { Spell, Power, LesserPower, Ability, Shout, Other };

    struct SpellEntry
    {
        std::string name;
        std::string description;       // game text, may be empty
        std::string source;            // defining plugin, empty = unknown
        bool        perkGranted{ false };   // an ability that a listed perk with the same name brings along
        bool        internal{ false };      // a mod's helper ability (name keyword, or every effect hidden in the UI and no text)
        std::vector<std::string> tags;      // class-inference tags from the effects (fire, frost, shock, heal, undeadHunt, necro, daedra)
        SpellKind   kind{ SpellKind::Spell };
        std::string school;            // game-localized skill name, empty = none
        int         schoolSkill{ -1 }; // 0..17, -1 = none
        float       cost{ -1.0f };     // magicka, <0 = unknown
        std::string origin;            // "record" / "added" / "race" - developer text only
    };

    enum class SheetPath { None, Record, Scan };   // how perks / spells were gathered, drives the UI hint

    struct MemberSheet
    {
        std::string memberId;
        SheetSource source{ SheetSource::Unavailable };
        float       capturedDay{ -1.0f };   // game days passed at capture, for the "N days ago" text
        bool        dead{ false };
        bool        player{ false };        // the Commander: the sheet is not provided in 0.3.3

        int         level{ 0 };             // 0 = unknown
        bool        levelScaled{ false };   // follows the player's level
        std::string race;
        std::string sex;                    // "male" / "female" / empty

        StatValue   health, magicka, stamina, carryWeight, armor;
        std::vector<std::pair<std::string, StatValue>> resistances;   // key ("fire", "frost", "shock", "magic", "poison", "disease"), value

        std::vector<SkillEntry> skills;     // up to 18, in stable index order
        std::array<int, kSkillCount> treeSizes{};   // perks in each skill's tree (0 = unknown), for the class inference
        std::vector<PerkEntry>  perks;
        std::vector<SpellEntry> spells;
        std::vector<SpellEntry> shouts;
        int                     unexpandedLeveledLists{ 0 };

        SheetPath perkPath{ SheetPath::None };
        SheetPath spellPath{ SheetPath::None };
    };

    // ---- presentation helpers (pure) ---------------------------------------------------------
    [[nodiscard]] float       Delta(const StatValue& a_value);                  // current - permanent, 0 when unknown
    [[nodiscard]] std::string FormatStat(const StatValue& a_value);            // "45", "62 (+10)", "-" when unknown
    [[nodiscard]] std::string FormatPair(const StatValue& a_value);            // "412 / 412" (current / permanent), "-" when unknown
    [[nodiscard]] int         AgeDays(float a_today, float a_captured);        // whole days, never negative, 0 when unknown

    struct PerkGroup
    {
        std::string            tree;       // skill name; empty = not in a skill tree
        int                    treeSkill{ -1 };
        std::vector<PerkEntry> perks;
    };

    struct SpellGroup
    {
        SpellKind              kind{ SpellKind::Spell };
        std::string            school;     // empty = none
        int                    schoolSkill{ -1 };
        std::vector<SpellEntry> spells;
    };

    // The page shows three separate lists. Within each, entries are ordered by defining plugin (base game
    // first) so a mod's entries sit together, but the plugin name itself is only shown in the tooltip.
    struct SpellSections
    {
        std::vector<SpellEntry> spells;      // kind Spell
        std::vector<SpellEntry> powers;      // Power, LesserPower
        std::vector<SpellEntry> abilities;   // Ability and everything else
    };

    // Perks in a skill tree first (tree order, then level, then name). Every perk outside the skill trees goes
    // into ONE trailing group, ordered by defining plugin so a mod's perks stay together.
    [[nodiscard]] std::vector<PerkGroup>  GroupPerks(std::vector<PerkEntry> a_perks);
    // Spells grouped by school (school order, then name). Used for the "Spells" list only.
    [[nodiscard]] std::vector<SpellGroup> GroupSpells(std::vector<SpellEntry> a_spells);
    // Splits a mixed list into the three page lists and orders powers / abilities by plugin then name.
    [[nodiscard]] SpellSections           SplitSpells(std::vector<SpellEntry> a_spells);

    // Expands the <mag>, <dur> and <area> tokens of an effect description with the effect's own numbers.
    // Any other <...> token is dropped, an unclosed '<' is kept as text.
    [[nodiscard]] std::string ExpandEffectText(std::string_view a_text, float a_magnitude, int a_duration, int a_area);

    // True when the name contains one of the keywords, case-insensitively. Empty names and empty keywords never match.
    [[nodiscard]] bool IsInternalName(std::string_view a_name, const std::vector<std::string>& a_keywords);
    // Built-in keyword list, used when data/.../sheet_internal.json is missing or unreadable.
    [[nodiscard]] const std::vector<std::string>& DefaultInternalKeywords();
    // Counts of entries flagged internal.
    struct InternalCounts { int perks{ 0 }; int spells{ 0 }; [[nodiscard]] int Total() const { return perks + spells; } };
    [[nodiscard]] InternalCounts CountInternal(const struct MemberSheet& a_sheet);

    // Base-game plugins (Skyrim, its updates and the official DLC, Creation Club "cc*") sort before mods.
    [[nodiscard]] bool IsBaseGamePlugin(std::string_view a_plugin);

    // Drops exact duplicates (same name, kind and source) and marks abilities that a listed perk grants.
    // Returns how many spells carry perkGranted afterwards.
    int TidySpells(std::vector<SpellEntry>& a_spells, const std::vector<PerkEntry>& a_perks);
    // Skills filtered to one group, in stable index order.
    [[nodiscard]] std::vector<const SkillEntry*> SkillsOf(const MemberSheet& a_sheet, SkillGroup a_group);
}

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "domain/MemberSheet.h"

using namespace SW::Domain;

namespace
{
    StatValue Stat(float a_current, float a_permanent)
    {
        StatValue v;
        v.current = a_current;
        v.permanent = a_permanent;
        v.base = a_permanent;
        v.known = true;
        return v;
    }

    PerkEntry Perk(std::string a_name, int a_skill, int a_level, std::string a_tree = {}, std::string a_source = {})
    {
        PerkEntry p;
        p.source = std::move(a_source);
        p.name = std::move(a_name);
        p.treeSkill = a_skill;
        p.requiredLevel = a_level;
        p.tree = a_skill >= 0 && a_tree.empty() ? std::string(SkillKey(a_skill)) : std::move(a_tree);
        return p;
    }

    SpellEntry Spell(std::string a_name, SpellKind a_kind, int a_school = -1, std::string a_source = {})
    {
        SpellEntry s;
        s.source = std::move(a_source);
        s.name = std::move(a_name);
        s.kind = a_kind;
        s.schoolSkill = a_school;
        s.school = a_school >= 0 ? std::string(SkillKey(a_school)) : std::string{};
        return s;
    }
}

TEST_CASE("Sheet: skills are grouped six by six in stable index order", "[sheet]")
{
    int combat = 0, stealth = 0, magic = 0;
    for (int i = 0; i < kSkillCount; ++i) {
        switch (SkillGroupOf(i)) {
            case SkillGroup::Combat: ++combat; break;
            case SkillGroup::Stealth: ++stealth; break;
            case SkillGroup::Magic: ++magic; break;
        }
        CHECK_FALSE(SkillKey(i).empty());
    }
    CHECK(combat == 6);
    CHECK(stealth == 6);
    CHECK(magic == 6);
    CHECK(SkillGroupOf(0) == SkillGroup::Combat);     // one-handed
    CHECK(SkillGroupOf(8) == SkillGroup::Stealth);    // lockpicking
    CHECK(SkillGroupOf(14) == SkillGroup::Magic);     // destruction
    CHECK(SkillKey(-1).empty());
    CHECK(SkillKey(kSkillCount).empty());

    std::vector<std::string_view> keys;
    for (int i = 0; i < kSkillCount; ++i) keys.push_back(SkillKey(i));
    std::ranges::sort(keys);
    CHECK(std::ranges::adjacent_find(keys) == keys.end());   // no duplicated key

    MemberSheet sheet;
    for (int i = kSkillCount - 1; i >= 0; --i) {   // inserted in reverse order
        SkillEntry e;
        e.skill = i;
        sheet.skills.push_back(e);
    }
    const auto magicSkills = SkillsOf(sheet, SkillGroup::Magic);
    REQUIRE(magicSkills.size() == 6);
    CHECK(magicSkills.front()->skill == 12);
    CHECK(magicSkills.back()->skill == 17);
}

TEST_CASE("Sheet: stat formatting never invents a value", "[sheet]")
{
    CHECK(FormatStat(StatValue{}) == "-");
    CHECK(FormatPair(StatValue{}) == "-");
    CHECK(Delta(StatValue{}) == 0.0f);

    CHECK(FormatStat(Stat(45, 45)) == "45");
    CHECK(FormatStat(Stat(62, 52)) == "62 (+10)");
    CHECK(FormatStat(Stat(30, 45)) == "30 (-15)");
    CHECK(FormatStat(Stat(45.2f, 45.0f)) == "45");   // sub-half-point drift is noise
    CHECK(FormatPair(Stat(380, 412)) == "380 / 412");

    // zero is a real value when it is known
    StatValue zero = Stat(0, 0);
    CHECK(FormatStat(zero) == "0");
}

TEST_CASE("Sheet: age text counts whole game days", "[sheet]")
{
    CHECK(AgeDays(10.0f, 7.9f) == 2);
    CHECK(AgeDays(10.0f, 10.0f) == 0);
    CHECK(AgeDays(5.0f, 10.0f) == 0);     // game day went backwards (older save): never negative
    CHECK(AgeDays(10.0f, -1.0f) == 0);    // unknown capture day
}

TEST_CASE("Sheet: perks group by skill tree, other last, level then name", "[sheet]")
{
    std::vector<PerkEntry> perks{
        Perk("Zeal", -1, 0),
        Perk("Armsman 2", 0, 20),
        Perk("Armsman 1", 0, 0),
        Perk("Fire Mastery", 14, 30),
        Perk("Barbarian", 1, 0),
        Perk("Alpha", 0, 0),
    };
    const auto groups = GroupPerks(perks);
    REQUIRE(groups.size() == 4);
    CHECK(groups[0].treeSkill == 0);
    CHECK(groups[0].perks.size() == 3);
    CHECK(groups[0].perks[0].name == "Alpha");        // level 0, name order
    CHECK(groups[0].perks[1].name == "Armsman 1");
    CHECK(groups[0].perks[2].name == "Armsman 2");    // level 20 last
    CHECK(groups[1].treeSkill == 1);
    CHECK(groups[2].treeSkill == 14);
    CHECK(groups[3].treeSkill == -1);                 // unknown tree goes last
    CHECK(groups[3].tree.empty());

    CHECK(GroupPerks({}).empty());
}

TEST_CASE("Sheet: spells group by kind, schools only split real spells", "[sheet]")
{
    std::vector<SpellEntry> spells{
        Spell("Waterbreathing", SpellKind::Ability),
        Spell("Flames", SpellKind::Spell, 14),
        Spell("Healing", SpellKind::Spell, 16),
        Spell("Candlelight", SpellKind::Spell, 12),
        Spell("Voice of the Emperor", SpellKind::Power),
        Spell("Resist Frost", SpellKind::Ability, 14),   // an ability's school must be ignored
        Spell("Fire Rune", SpellKind::Spell, 14),
    };
    const auto groups = GroupSpells(spells);
    REQUIRE(groups.size() == 5);
    CHECK(groups[0].kind == SpellKind::Spell);
    CHECK(groups[0].schoolSkill == 12);               // alteration first
    CHECK(groups[1].kind == SpellKind::Spell);
    CHECK(groups[1].schoolSkill == 14);               // destruction
    REQUIRE(groups[1].spells.size() == 2);
    CHECK(groups[1].spells[0].name == "Fire Rune");   // name order inside a school
    CHECK(groups[2].schoolSkill == 16);
    CHECK(groups[3].kind == SpellKind::Power);
    CHECK(groups[4].kind == SpellKind::Ability);
    CHECK(groups[4].spells.size() == 2);              // both abilities in one group
    CHECK(groups[4].school.empty());

    CHECK(GroupSpells({}).empty());
}

TEST_CASE("Sheet: the sheet never repeats what the roster profile already shows", "[sheet][contract]")
{
    // MemberSheet must stay the complement of the roster profile (docs/20 section 1.1a).
    // These identity fields are deliberately absent from the struct; if one is added, this test
    // must be changed on purpose, together with the design document.
    MemberSheet sheet;
    sheet.memberId = "sofia";
    CHECK(sheet.source == SheetSource::Unavailable);
    CHECK(sheet.level == 0);
    CHECK(sheet.perks.empty());
    CHECK(sheet.spells.empty());
    CHECK(sheet.shouts.empty());
    CHECK(sheet.perkPath == SheetPath::None);
    CHECK(sheet.spellPath == SheetPath::None);
    CHECK_FALSE(sheet.player);
}

TEST_CASE("Sheet: English and Chinese interface keys stay in step", "[sheet][l10n]")
{
    using nlohmann::json;
    const std::string root = SW_SOURCE_DIR;
    std::ifstream enFile(root + "/data/SKSE/Plugins/SkyrimWarband/lang/en/ui.json");
    std::ifstream zhFile(root + "/localization/zh-CN/SKSE/Plugins/SkyrimWarband/lang/zh-CN/ui.json");
    REQUIRE(enFile.good());
    REQUIRE(zhFile.good());
    const auto en = json::parse(enFile);
    const auto zh = json::parse(zhFile);

    std::size_t sheetKeys = 0;
    for (const auto& [key, value] : en.items()) {
        if (!key.starts_with("sheet.")) continue;
        ++sheetKeys;
        CHECK(zh.contains(key));
        if (zh.contains(key)) {
            // same {placeholders} on both sides
            const auto count = [](const std::string& s) { return std::ranges::count(s, '{'); };
            CHECK(count(zh[key].get<std::string>()) == count(value.get<std::string>()));
        }
    }
    CHECK(sheetKeys > 0);   // the keys exist at all
    for (int i = 0; i < kSkillCount; ++i) {
        CHECK_FALSE(SkillKey(i).empty());
    }
}

TEST_CASE("Sheet: perks outside the skill trees are grouped by the plugin that brought them", "[sheet]")
{
    const std::vector<PerkEntry> perks{
        Perk("Alchemy Controller", -1, 0, "", "Apothecary.esp"),
        Perk("Dodge Roll", -1, 0, "", "DodgeMod.esp"),
        Perk("Sky Child", -1, 0, "", "Skyrim.esm"),
        Perk("Armsman", 0, 0, "One-handed", "Skyrim.esm"),
        Perk("Enchanting Controller", -1, 0, "", "Thaumaturgy.esp"),
        Perk("Second Apothecary Perk", -1, 5, "", "Apothecary.esp"),
        Perk("Mystery", -1, 0, "", ""),
    };
    const auto groups = GroupPerks(perks);
    REQUIRE(groups.size() == 6);
    CHECK(groups[0].treeSkill == 0);                          // trees first
    CHECK(groups[0].source.empty());
    CHECK(groups[1].source == "Skyrim.esm");                  // base game before mods
    CHECK(groups[2].source == "Apothecary.esp");              // mods alphabetical
    CHECK(groups[2].perks.size() == 2);
    CHECK(groups[2].perks[0].name == "Alchemy Controller");   // level 0 before level 5
    CHECK(groups[3].source == "DodgeMod.esp");
    CHECK(groups[4].source == "Thaumaturgy.esp");
    CHECK(groups[5].source.empty());                          // unknown source last
    CHECK(groups[5].treeSkill == -1);
}

TEST_CASE("Sheet: abilities group by plugin, spells still by school", "[sheet]")
{
    std::vector<SpellEntry> spells{
        Spell("Nord Blood", SpellKind::Ability, -1, "Skyrim.esm"),
        Spell("Race Monitor", SpellKind::Ability, -1, "RaceMod.esp"),
        Spell("Flames", SpellKind::Spell, 14, "Skyrim.esm"),
        Spell("Follower Spell", SpellKind::Ability, -1, "RaceMod.esp"),
        Spell("Voice", SpellKind::Power, -1, "Skyrim.esm"),
    };
    const auto groups = GroupSpells(spells);
    REQUIRE(groups.size() == 4);
    CHECK(groups[0].kind == SpellKind::Spell);
    CHECK(groups[0].source.empty());
    CHECK(groups[1].kind == SpellKind::Power);
    CHECK(groups[1].source == "Skyrim.esm");
    CHECK(groups[2].kind == SpellKind::Ability);
    CHECK(groups[2].source == "Skyrim.esm");                  // base game first
    CHECK(groups[3].source == "RaceMod.esp");
    CHECK(groups[3].spells.size() == 2);
}

TEST_CASE("Sheet: base-game plugin detection", "[sheet]")
{
    CHECK(IsBaseGamePlugin("Skyrim.esm"));
    CHECK(IsBaseGamePlugin("skyrim.ESM"));
    CHECK(IsBaseGamePlugin("Dawnguard.esm"));
    CHECK(IsBaseGamePlugin("ccBGSSSE001-Fish.esm"));
    CHECK_FALSE(IsBaseGamePlugin("Apothecary.esp"));
    CHECK_FALSE(IsBaseGamePlugin("Cats.esp"));          // starts with "c" but not a Creation Club file
    CHECK_FALSE(IsBaseGamePlugin(""));
}

TEST_CASE("Sheet: duplicate abilities collapse and perk-granted ones are marked", "[sheet]")
{
    std::vector<PerkEntry> perks{ Perk("Intruder", 9, 0, "", "Skyrim.esm") };
    std::vector<SpellEntry> spells{
        Spell("Nord Blood", SpellKind::Ability, -1, "Skyrim.esm"),
        Spell("Nord Blood", SpellKind::Ability, -1, "Skyrim.esm"),      // exact duplicate
        Spell("Nord Blood", SpellKind::Ability, -1, "OtherMod.esp"),    // same name, other plugin: kept
        Spell("Intruder", SpellKind::Ability, -1, "Skyrim.esm"),
        Spell("Intruder", SpellKind::Spell, 9, "Skyrim.esm"),           // a real spell is never folded away
    };
    const int granted = TidySpells(spells, perks);
    CHECK(spells.size() == 4);
    CHECK(granted == 1);
    int marked = 0;
    for (const auto& s : spells) {
        if (s.perkGranted) {
            ++marked;
            CHECK(s.kind == SpellKind::Ability);
            CHECK(s.name == "Intruder");
        }
    }
    CHECK(marked == 1);

    std::vector<SpellEntry> none;
    CHECK(TidySpells(none, perks) == 0);
}

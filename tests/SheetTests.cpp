#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>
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

TEST_CASE("Sheet: perks outside the trees form one trailing group, a mod's perks stay together", "[sheet]")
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
    REQUIRE(groups.size() == 2);                              // one tree group + ONE trailing group
    CHECK(groups[0].treeSkill == 0);
    CHECK(groups[1].treeSkill == -1);
    CHECK(groups[1].tree.empty());
    REQUIRE(groups[1].perks.size() == 6);
    // base game first, then mods alphabetically, unknown source last; level then name inside a plugin
    CHECK(groups[1].perks[0].name == "Sky Child");
    CHECK(groups[1].perks[1].name == "Alchemy Controller");
    CHECK(groups[1].perks[2].name == "Second Apothecary Perk");
    CHECK(groups[1].perks[3].name == "Dodge Roll");
    CHECK(groups[1].perks[4].name == "Enchanting Controller");
    CHECK(groups[1].perks[5].name == "Mystery");
}

TEST_CASE("Sheet: spells group by school only", "[sheet]")
{
    std::vector<SpellEntry> spells{
        Spell("Flames", SpellKind::Spell, 14, "Skyrim.esm"),
        Spell("Healing", SpellKind::Spell, 16, "Skyrim.esm"),
        Spell("Candlelight", SpellKind::Spell, 12, "Skyrim.esm"),
        Spell("Fire Rune", SpellKind::Spell, 14, "Skyrim.esm"),
        Spell("Mod Cantrip", SpellKind::Spell, -1, "SomeMod.esp"),
    };
    const auto groups = GroupSpells(spells);
    REQUIRE(groups.size() == 4);
    CHECK(groups[0].schoolSkill == 12);
    CHECK(groups[1].schoolSkill == 14);
    REQUIRE(groups[1].spells.size() == 2);
    CHECK(groups[1].spells[0].name == "Fire Rune");
    CHECK(groups[2].schoolSkill == 16);
    CHECK(groups[3].schoolSkill == -1);                       // no school last
    CHECK(groups[3].school.empty());
    CHECK(GroupSpells({}).empty());
}

TEST_CASE("Sheet: spells, powers and abilities are three separate lists", "[sheet]")
{
    std::vector<SpellEntry> spells{
        Spell("Nord Blood", SpellKind::Ability, -1, "Skyrim.esm"),
        Spell("Race Monitor", SpellKind::Ability, -1, "RaceMod.esp"),
        Spell("Flames", SpellKind::Spell, 14, "Skyrim.esm"),
        Spell("Follower Spell", SpellKind::Ability, -1, "AaaMod.esp"),
        Spell("Voice of the Emperor", SpellKind::Power, -1, "Skyrim.esm"),
        Spell("Minor Gift", SpellKind::LesserPower, -1, "Skyrim.esm"),
        Spell("Odd One", SpellKind::Other, -1, "Skyrim.esm"),
        Spell("Ancient", SpellKind::Shout, -1, "Skyrim.esm"),
    };
    const auto sections = SplitSpells(spells);
    REQUIRE(sections.spells.size() == 1);
    CHECK(sections.spells[0].name == "Flames");
    REQUIRE(sections.powers.size() == 2);                     // power and lesser power together
    REQUIRE(sections.abilities.size() == 5);                  // abilities and everything else
    // base game before mods, mods alphabetically, then by name
    CHECK(sections.abilities[0].name == "Ancient");
    CHECK(sections.abilities[1].name == "Nord Blood");
    CHECK(sections.abilities[2].name == "Odd One");
    CHECK(sections.abilities[3].source == "AaaMod.esp");
    CHECK(sections.abilities[4].source == "RaceMod.esp");

    const auto empty = SplitSpells({});
    CHECK(empty.spells.empty());
    CHECK(empty.powers.empty());
    CHECK(empty.abilities.empty());
}

TEST_CASE("Sheet: effect descriptions expand their own numbers and drop unknown tokens", "[sheet]")
{
    CHECK(ExpandEffectText("Fortify health by <mag> points for <dur> seconds.", 25.0f, 60, 0) ==
          "Fortify health by 25 points for 60 seconds.");
    CHECK(ExpandEffectText("Damage <MAG> in <area> feet", 12.5f, 0, 10) == "Damage 12.5 in 10 feet");   // case-insensitive
    CHECK(ExpandEffectText("Unknown <foo> token stays gone", 1, 1, 1) == "Unknown  token stays gone");
    CHECK(ExpandEffectText("a < b and no closing", 1, 1, 1) == "a < b and no closing");                 // unclosed '<' kept
    CHECK(ExpandEffectText("", 1, 1, 1).empty());
    CHECK(ExpandEffectText("plain text", 5, 5, 5) == "plain text");
    CHECK(ExpandEffectText("<mag>", 0.0f, 0, 0) == "0");                                                // zero is a real value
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

TEST_CASE("Sheet: internal helper names are recognised case-insensitively, real content is left alone", "[sheet]")
{
    const auto& words = DefaultInternalKeywords();
    REQUIRE_FALSE(words.empty());

    // names observed in the 2026-12-27 in-game probe
    CHECK(IsInternalName("Dodge Roll Controller Spell", words));
    CHECK(IsInternalName("Follower Registration Spell", words));
    CHECK(IsInternalName("General Racial Adjuster", words));
    CHECK(IsInternalName("Nord Race Monitor", words));
    CHECK(IsInternalName("Stamina Controller Ability", words));
    CHECK(IsInternalName("Apothecary and Thaumaturgy Controller", words));
    CHECK(IsInternalName("Bleed CONTROLLER Perk", words));        // case-insensitive
    CHECK(IsInternalName("附魔控制器", words));                     // Chinese name from the same mods

    // things a player actually owns must never be swallowed
    CHECK_FALSE(IsInternalName("Armsman", words));
    CHECK_FALSE(IsInternalName("诺德人血统", words));
    CHECK_FALSE(IsInternalName("Healing", words));
    CHECK_FALSE(IsInternalName("Fire Mastery", words));
    CHECK_FALSE(IsInternalName("", words));
    CHECK_FALSE(IsInternalName("Controller", {}));                 // no keywords, no match
    CHECK_FALSE(IsInternalName("Controller", { "" }));             // an empty keyword never matches everything
}

TEST_CASE("Sheet: internal counts add up over perks and spells", "[sheet]")
{
    MemberSheet sheet;
    CHECK(CountInternal(sheet).Total() == 0);
    PerkEntry a = Perk("A", -1, 0), b = Perk("B", -1, 0);
    a.internal = true;
    sheet.perks = { a, b };
    SpellEntry s1 = Spell("S1", SpellKind::Ability), s2 = Spell("S2", SpellKind::Ability), s3 = Spell("S3", SpellKind::Spell, 14);
    s1.internal = true;
    s2.internal = true;
    sheet.spells = { s1, s2, s3 };
    const auto counts = CountInternal(sheet);
    CHECK(counts.perks == 1);
    CHECK(counts.spells == 2);
    CHECK(counts.Total() == 3);
}

TEST_CASE("Sheet: the shipped keyword file is valid and covers the default list", "[sheet][contract]")
{
    using nlohmann::json;
    std::ifstream file(std::string(SW_SOURCE_DIR) + "/data/SKSE/Plugins/SkyrimWarband/sheet_internal.json");
    REQUIRE(file.good());
    const auto doc = json::parse(file);
    REQUIRE(doc.contains("keywords"));
    std::vector<std::string> shipped;
    for (const auto& k : doc["keywords"]) shipped.push_back(k.get<std::string>());
    for (const auto& word : DefaultInternalKeywords()) {
        CHECK(std::ranges::find(shipped, word) != shipped.end());   // the built-in fallback never drifts from the data file
    }

    std::ifstream settings(std::string(SW_SOURCE_DIR) + "/data/SKSE/Plugins/SkyrimWarband/settings.json");
    REQUIRE(settings.good());
    CHECK(json::parse(settings).value("hideInternalAbilities", false));   // hidden by default
}

namespace
{
    std::string ReadSource(const std::string& a_relative)
    {
        std::ifstream file(std::string(SW_SOURCE_DIR) + a_relative);
        REQUIRE(file.good());
        std::stringstream text;
        text << file.rdbuf();
        return text.str();
    }

    // Text of every ProcessEvent(...) body in a file: from its signature to the closing brace at the same depth.
    std::vector<std::string> ProcessEventBodies(const std::string& a_source)
    {
        std::vector<std::string> bodies;
        for (std::size_t at = a_source.find("ProcessEvent("); at != std::string::npos; at = a_source.find("ProcessEvent(", at + 1)) {
            const auto open = a_source.find('{', at);
            if (open == std::string::npos) break;
            int         depth = 0;
            std::size_t i = open;
            for (; i < a_source.size(); ++i) {
                if (a_source[i] == '{') ++depth;
                if (a_source[i] == '}' && --depth == 0) break;
            }
            bodies.push_back(a_source.substr(open, i - open + 1));
        }
        return bodies;
    }
}

TEST_CASE("Developer probes register no event listeners (S-31 freeze diagnosis, 2027-01-01)", "[contract][probes]")
{
    // The S-31 probe listened to TESTopicInfoEvent on the engine's dialogue threads, read MenuTopicManager and the speaker's
    // name there and wrote a log line synchronously: about 15 lines a second for a whole session, and a break of the
    // rule in docs/17 P1-3 (an event thread only looks at plain values). It was removed in 0.3.3. This guards it:
    // the probe sources may not register or implement an event sink again.
    const auto src = ReadSource("/src/game/Spikes.cpp");
    CHECK(src.find("AddEventSink") == std::string::npos);
    CHECK(src.find("BSTEventSink") == std::string::npos);
    CHECK(ProcessEventBodies(src).empty());
}

TEST_CASE("Event-thread listeners only look at plain values (docs/17 P1-3)", "[contract][probes]")
{
    // Inside any ProcessEvent body: no actor names, no menu / dialogue manager state, no log-per-event. Work that needs
    // them is handed to the main thread with SKSE::GetTaskInterface()->AddTask. Checking the bodies, not the whole file,
    // because DialogueWatch legitimately calls GetDisplayFullName from the main-thread task it posts.
    std::size_t bodies = 0;
    for (const char* file : { "/src/game/DialogueWatch.cpp", "/src/game/FeeWaiver.cpp", "/src/game/IntelWatch.cpp", "/src/game/Candidates.cpp" }) {
        for (const auto& body : ProcessEventBodies(ReadSource(file))) {
            ++bodies;
            INFO(file);
            CHECK(body.find("GetDisplayFullName") == std::string::npos);
            CHECK(body.find("GetName()") == std::string::npos);
            CHECK(body.find("lastSelectedDialogue") == std::string::npos);
            CHECK(body.find("MenuTopicManager") == std::string::npos);
            // never one log line per event: a log call is only allowed AFTER at least one early-return filter
            const auto log = body.find("logger::");
            if (log != std::string::npos) {
                const auto filter = body.find("return RE::BSEventNotifyControl::kContinue");
                CHECK(filter != std::string::npos);
                CHECK(filter < log);
            }
        }
    }
    CHECK(bodies >= 6);   // the scan really found the listeners
}

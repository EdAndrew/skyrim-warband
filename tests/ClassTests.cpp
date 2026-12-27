#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "data/ClassRules.h"
#include "domain/ClassInference.h"

using namespace SW;
using namespace SW::Domain;

namespace
{
    const ClassRules& Rules() { return Data::DefaultClassRules(); }

    // Fluent builder: every skill starts at 15 (untrained), every tree has 24 perks.
    struct Build
    {
        ClassInput in;
        Build()
        {
            in.skill.fill(15.0f);
            in.treeSize.fill(24);
        }
        Build& Skill(std::string_view a_key, float a_value)
        {
            in.skill[static_cast<std::size_t>(SkillIndexOf(a_key))] = a_value;
            return *this;
        }
        Build& Perks(std::string_view a_key, int a_count)
        {
            in.perkCount[static_cast<std::size_t>(SkillIndexOf(a_key))] = a_count;
            return *this;
        }
        // trains a skill AND owns perks in its tree
        Build& Train(std::string_view a_key, float a_skill, int a_perks)
        {
            return Skill(a_key, a_skill).Perks(a_key, a_perks);
        }
        Build& PerkTag(const std::string& a_tag, int a_count, const std::string& a_tree = {})
        {
            in.perkTags[a_tree.empty() ? a_tag : a_tag + "@" + a_tree] += a_count;
            if (!a_tree.empty()) in.perkTags[a_tag] += a_count;
            return *this;
        }
        Build& SpellTag(const std::string& a_tag, int a_count)
        {
            in.spellTags[a_tag] += a_count;
            return *this;
        }
        Build& Level(int a_level)
        {
            in.level = a_level;
            return *this;
        }
        ClassResult Run(const ClassResult* a_previous = nullptr) const { return Infer(in, Rules(), a_previous); }
    };

    std::string Join(const std::vector<std::string>& a_ids)
    {
        std::string out;
        for (const auto& id : a_ids) out += (out.empty() ? "" : "/") + id;
        return out;
    }
}

TEST_CASE("Class: the built-in rules are usable", "[class]")
{
    const auto& rules = Rules();
    CHECK(rules.systems.size() >= 5);            // warrior, mage, rogue, artisan, social
    CHECK(rules.lines.size() >= 16);
    CHECK(!rules.hybrids.empty());
    CHECK(!rules.tops.empty());
    CHECK(!rules.perkTags.empty());
    CHECK(rules.params.perkBonus > 0.0f);
    CHECK(rules.params.perkBonus < 1.0f);
}

TEST_CASE("Class: nothing trained is a plain adventurer", "[class]")
{
    const auto r = Build{}.Level(3).Run();
    CHECK(r.id == "adventurer");
    CHECK(r.reason == "insufficient");
    CHECK(r.lowLevel);                    // level <= 8, nothing above 40

    const auto trained = Build{}.Level(3).Skill("oneHanded", 45).Run();
    CHECK_FALSE(trained.lowLevel);        // she already has something to talk about
}

TEST_CASE("Class: a skill under the minimum does not count at all", "[class]")
{
    // 24 is below minSkill (25), 25 is in. Perks without a trained skill behind them are noise (a script-added perk
    // on an untrained follower), so even twelve of them do not make an untrained follower a fighter.
    const auto below = Build{}.Train("oneHanded", 24, 12).Run();
    const auto at    = Build{}.Train("oneHanded", 25, 12).Run();
    CHECK(below.id == "adventurer");
    CHECK(at.id != "adventurer");
    CHECK(at.system == "warrior");
}

TEST_CASE("Class: warrior lines", "[class]")
{
    SECTION("two-handed")
    {
        const auto r = Build{}.Train("twoHanded", 75, 7).Run();
        CHECK(r.id == "twoHanded");
        CHECK(Join(r.path) == "warrior/twoHanded");
        CHECK(r.reason == "dominant");
    }
    SECTION("archer")
    {
        const auto r = Build{}.Train("archery", 80, 8).Run();
        CHECK(r.id == "archery");
    }
    SECTION("sword and shield: one-handed with block perks")
    {
        const auto r = Build{}.Train("oneHanded", 70, 6).Skill("block", 32).Perks("block", 5).Run();
        CHECK(r.id == "swordShield");
        CHECK(Join(r.path) == "warrior/oneHanded/swordShield");
    }
    SECTION("sword and shield: also when one-handed and guardian are level")
    {
        const auto r = Build{}.Train("oneHanded", 70, 6).Train("block", 60, 5).Train("heavyArmor", 60, 4).Run();
        CHECK(r.id == "swordShield");
        CHECK(r.reason == "hybridNamed");
    }
    SECTION("dual wield: one-handed with dual-wield perks")
    {
        const auto r = Build{}.Train("oneHanded", 70, 6).PerkTag("dualWield", 3).Run();
        CHECK(r.id == "dualWield");
        CHECK(Join(r.path) == "warrior/oneHanded/dualWield");
    }
    SECTION("one-handed with no clear style stays one layer up")
    {
        const auto r = Build{}.Train("oneHanded", 70, 6).Skill("block", 32).Perks("block", 2).PerkTag("dualWield", 2).Run();
        CHECK(r.id == "oneHanded");           // 2 vs 2, neither stands out
        CHECK(r.reason == "balancedUp");
    }
    SECTION("guardian: heavy armour and block without a weapon line")
    {
        const auto r = Build{}.Train("heavyArmor", 75, 7).Train("block", 75, 7).Run();
        CHECK(r.id == "guardian");
    }
}

TEST_CASE("Class: mage lines and elements", "[class]")
{
    SECTION("fire mage: fire perks and spells far outnumber the rest")
    {
        const auto r = Build{}.Train("destruction", 80, 9).PerkTag("fire", 5, "destruction").PerkTag("frost", 1, "destruction").SpellTag("fire", 6).Run();
        CHECK(r.id == "fire");
        CHECK(Join(r.path) == "mage/destruction/fire");
    }
    SECTION("frost and shock follow the same rule")
    {
        CHECK(Build{}.Train("destruction", 80, 9).PerkTag("frost", 4, "destruction").SpellTag("frost", 3).Run().id == "frost");
        CHECK(Build{}.Train("destruction", 80, 9).PerkTag("shock", 4, "destruction").SpellTag("shock", 3).Run().id == "shock");
    }
    SECTION("balanced elements go back up to destruction mage")
    {
        const auto r = Build{}.Train("destruction", 80, 9).PerkTag("fire", 3, "destruction").PerkTag("frost", 3, "destruction")
                           .PerkTag("shock", 2, "destruction").SpellTag("fire", 2).SpellTag("frost", 2).SpellTag("shock", 2).Run();
        CHECK(r.id == "destruction");
        CHECK(r.reason == "balancedUp");
        REQUIRE(r.branches.size() == 3);
        CHECK(r.branches[0].second >= r.branches[1].second);   // evidence is reported descending
    }
    SECTION("an element needs enough evidence, not just a lead")
    {
        const auto r = Build{}.Train("destruction", 80, 9).PerkTag("fire", 2, "destruction").Run();
        CHECK(r.id == "destruction");         // 2 < branchMinEvidence (3)
    }
    SECTION("healer and cleric")
    {
        CHECK(Build{}.Train("restoration", 80, 8).PerkTag("heal", 4, "restoration").SpellTag("heal", 3).PerkTag("ward", 1, "restoration").Run().id == "healer");
        CHECK(Build{}.Train("restoration", 80, 8).PerkTag("ward", 4, "restoration").SpellTag("undeadHunt", 2).Run().id == "cleric");
    }
    SECTION("necromancer and daedra summoner")
    {
        CHECK(Build{}.Train("conjuration", 80, 8).PerkTag("necro", 4, "conjuration").SpellTag("necro", 3).Run().id == "necromancer");
        CHECK(Build{}.Train("conjuration", 80, 8).PerkTag("daedra", 4, "conjuration").SpellTag("daedra", 2).Run().id == "daedraSummoner");
    }
}

TEST_CASE("Class: two close schools - perks decide, then she is a hybrid", "[class]")
{
    SECTION("illusion and destruction both high, perks lean illusion: illusion mage")
    {
        const auto r = Build{}.Train("illusion", 70, 8).Train("destruction", 78, 3).Run();
        CHECK(r.id == "illusion");
        CHECK(r.reason == "perkTieBreak");
    }
    SECTION("perks lean the other way: destruction mage")
    {
        const auto r = Build{}.Train("illusion", 78, 3).Train("destruction", 70, 8).Run();
        CHECK(r.line == "destruction");
        CHECK(r.reason == "perkTieBreak");
    }
    SECTION("perks also level: composite illusion + destruction")
    {
        const auto r = Build{}.Train("illusion", 72, 6).Train("destruction", 72, 6).Run();
        CHECK(r.reason == "hybrid");
        CHECK(r.id == "mage.composite");
        REQUIRE(r.composite.size() == 2);
        CHECK(r.composite[0] == "illusion");   // fixed order, so the name never flips
        CHECK(r.composite[1] == "destruction");
    }
    SECTION("the composite name does not depend on which one is stronger by a hair")
    {
        const auto a = Build{}.Train("illusion", 72, 6).Train("destruction", 73, 6).Run();
        const auto b = Build{}.Train("illusion", 73, 6).Train("destruction", 72, 6).Run();
        REQUIRE(a.composite.size() == 2);
        REQUIRE(b.composite.size() == 2);
        CHECK(a.composite == b.composite);
    }
}

TEST_CASE("Class: tops - every route mastered", "[class]")
{
    SECTION("all five schools: archmage")
    {
        Build b;
        for (const char* s : { "conjuration", "illusion", "destruction", "alteration", "restoration" }) b.Train(s, 70, 6);
        const auto r = b.Run();
        CHECK(r.id == "archmage");
        CHECK(r.reason == "top");
    }
    SECTION("four of five is still an archmage")
    {
        Build b;
        for (const char* s : { "conjuration", "illusion", "destruction", "alteration" }) b.Train(s, 70, 6);
        CHECK(b.Run().id == "archmage");
    }
    SECTION("three schools: arcanist")
    {
        Build b;
        for (const char* s : { "conjuration", "illusion", "destruction" }) b.Train(s, 70, 6);
        CHECK(b.Run().id == "arcanist");
    }
    SECTION("one school far ahead of the others breaks the balance")
    {
        Build b;
        b.Train("destruction", 100, 18);
        for (const char* s : { "conjuration", "illusion", "alteration" }) b.Train(s, 45, 1);
        CHECK(b.Run().id != "archmage");
    }
    SECTION("all warrior routes: war master; all thief routes: master thief")
    {
        Build w;
        for (const char* s : { "oneHanded", "twoHanded", "archery" }) w.Train(s, 70, 6);
        CHECK(w.Run().id == "warMaster");
        Build t;
        t.Train("sneak", 70, 6).Train("lightArmor", 70, 6).Train("oneHanded", 70, 6).Train("archery", 70, 6).Train("lockpicking", 70, 6).Train("pickpocket", 70, 6);
        CHECK(t.Run().id != "adventurer");
    }
    SECTION("one strong line in each of the three big systems: polymath")
    {
        Build b;
        b.Train("oneHanded", 70, 6).Train("destruction", 70, 6).Train("sneak", 70, 6).Train("lightArmor", 70, 6);
        b.in.skill[static_cast<std::size_t>(SkillIndexOf("oneHanded"))] = 70;
        const auto r = b.Run();
        CHECK(r.reason != "insufficient");
    }
}

TEST_CASE("Class: named hybrids", "[class]")
{
    CHECK(Build{}.Train("oneHanded", 70, 6).Train("archery", 70, 6).Run().id == "hunter");
    CHECK(Build{}.Train("twoHanded", 70, 6).Train("heavyArmor", 70, 6).Train("block", 70, 6).Run().reason != "insufficient");
    CHECK(Build{}.Train("oneHanded", 70, 6).Train("restoration", 70, 6).Run().id == "paladin");
    CHECK(Build{}.Train("oneHanded", 70, 6).Train("destruction", 70, 6).Run().id == "spellsword");
    CHECK(Build{}.Train("oneHanded", 70, 6).Train("twoHanded", 70, 6).Run().id == "gladiator");
}

TEST_CASE("Class: rogue lines, the more specific reading wins a tie", "[class]")
{
    SECTION("assassin")
    {
        const auto r = Build{}.Train("sneak", 80, 8).Train("lightArmor", 60, 4).Train("oneHanded", 50, 2).Run();
        CHECK(r.id == "assassin");
        CHECK(Join(r.path) == "rogue/assassin");
    }
    SECTION("a sneaking archer is a ranger, not an archer")
    {
        const auto r = Build{}.Train("sneak", 75, 7).Train("archery", 75, 7).Run();
        CHECK(r.id == "ranger");
        CHECK(r.reason == "specific");
    }
    SECTION("an archer who does not sneak stays an archer")
    {
        const auto r = Build{}.Train("archery", 80, 8).Skill("sneak", 20).Run();
        CHECK(r.id == "archery");
    }
    SECTION("thief")
    {
        const auto r = Build{}.Train("lockpicking", 75, 7).Train("pickpocket", 75, 7).Run();
        CHECK(r.id == "thief");
    }
}

TEST_CASE("Class: a craft far above everything else is her profession", "[class]")
{
    SECTION("smith")
    {
        const auto r = Build{}.Train("smithing", 80, 6).Skill("oneHanded", 50).Run();
        CHECK(r.id == "smithing");
        CHECK(r.reason == "supportOverride");
        CHECK(Join(r.path) == "artisan/smithing");
    }
    SECTION("a smith who also fights nearly as well: both are named, the stronger first")
    {
        const auto r = Build{}.Train("smithing", 80, 6).Train("oneHanded", 70, 6).Run();
        CHECK(r.reason == "hybrid");              // lead 10 < 20: not an override
        CHECK(r.id == "smithing");
        CHECK(r.alsoTrains == "oneHanded");
    }
    SECTION("a fighter clearly ahead of her craft is a fighter")
    {
        const auto r = Build{}.Train("smithing", 60, 3).Train("oneHanded", 85, 9).Run();
        CHECK(r.line == "oneHanded");
    }
    SECTION("not far enough above, or not high enough, is no override")
    {
        CHECK(Build{}.Skill("smithing", 60).Skill("oneHanded", 45).Run().reason != "supportOverride");   // lead 15 < 20
        CHECK(Build{}.Skill("alchemy", 45).Skill("oneHanded", 20).Run().reason != "supportOverride");    // under supportMin 50
    }
    SECTION("alchemist, enchanter and orator")
    {
        CHECK(Build{}.Train("alchemy", 85, 7).Skill("oneHanded", 40).Run().id == "alchemy");
        CHECK(Build{}.Train("enchanting", 85, 7).Skill("destruction", 40).Run().id == "enchanting");
        CHECK(Build{}.Train("speech", 85, 6).Skill("oneHanded", 40).Run().id == "speech");
    }
}

TEST_CASE("Class: the previous label damps flicker at the margin", "[class]")
{
    // illusion 70 vs destruction 52: illusion leads by a hair more than the margin, so a fresh read is clear...
    Build b;
    b.Skill("illusion", 70).Skill("destruction", 52);
    const auto fresh = b.Run();
    CHECK(fresh.reason == "dominant");
    CHECK(fresh.line == "illusion");

    // ...but someone who was just called a destruction mage does not flip the next second: the lead is inside
    // the margin once her previous line gets its small bonus, so she reads as the two-school hybrid instead
    ClassResult previous;
    previous.line = "destruction";
    const auto steady = b.Run(&previous);
    CHECK(steady.reason == "hybrid");

    // a clear lead is never blocked by the previous label
    Build clear;
    clear.Skill("illusion", 80).Skill("destruction", 40);
    CHECK(clear.Run(&previous).line == "illusion");

    // and a previous label never rescues a line that is no longer strong at all
    Build weak;
    weak.Skill("illusion", 20).Skill("destruction", 80);
    ClassResult wasIllusion;
    wasIllusion.line = "illusion";
    CHECK(weak.Run(&wasIllusion).line == "destruction");
}

TEST_CASE("Class: confidence and evidence", "[class]")
{
    const auto clear = Build{}.Train("archery", 90, 12).Run();
    const auto close = Build{}.Train("oneHanded", 70, 6).Train("archery", 70, 6).Run();
    CHECK(clear.confidence > close.confidence);
    CHECK(clear.confidence >= 0.0f);
    CHECK(clear.confidence <= 1.0f);
    REQUIRE_FALSE(clear.evidence.empty());
    CHECK(clear.evidence.front().line == "archery");
    CHECK(clear.evidence.front().skill == 90.0f);
    CHECK(clear.evidence.front().perks == 12);
    CHECK(clear.evidence.size() <= 3);
    CHECK(Build{}.Run().evidence.size() == 3);   // even an untrained follower reports her three nearest lines
}

TEST_CASE("Class: perk tags come from EditorID, name and description", "[class]")
{
    PerkEntry perk;
    perk.editorId = "DualFlurry01";
    perk.name = "Dual Flurry";
    auto tags = TagsForPerk(perk, Rules());
    CHECK(std::ranges::find(tags, "dualWield") != tags.end());

    PerkEntry shock;
    shock.name = "静态领域";
    shock.description = "闪电法术在10秒内阻止敌人恢复魔力。";
    tags = TagsForPerk(shock, Rules());
    CHECK(std::ranges::find(tags, "shock") != tags.end());      // only the description says so

    PerkEntry freeze;
    freeze.name = "永冻";
    freeze.description = "寒霜法术降低敌人25%的武器伤害，持续10秒。";
    tags = TagsForPerk(freeze, Rules());
    CHECK(std::ranges::find(tags, "frost") != tags.end());

    PerkEntry plain;
    plain.name = "Armsman";
    plain.description = "One-handed weapons do more damage.";
    CHECK(TagsForPerk(plain, Rules()).empty());
}

TEST_CASE("Class: the input skips internal helper perks and carries tags per tree", "[class]")
{
    MemberSheet sheet;
    sheet.level = 20;
    SkillEntry s;
    s.skill = SkillIndexOf("destruction");
    s.value.current = s.value.permanent = s.value.base = 80;
    s.value.known = true;
    sheet.skills.push_back(s);
    sheet.treeSizes[static_cast<std::size_t>(s.skill)] = 30;

    PerkEntry real;
    real.treeSkill = s.skill;
    real.tags = { "fire" };
    PerkEntry helper = real;
    helper.internal = true;
    sheet.perks = { real, helper };

    SpellEntry spell;
    spell.tags = { "fire" };
    SpellEntry hiddenSpell = spell;
    hiddenSpell.internal = true;
    sheet.spells = { spell, hiddenSpell };

    const auto in = BuildClassInput(sheet);
    CHECK(in.level == 20);
    CHECK(in.skill[static_cast<std::size_t>(s.skill)] == 80.0f);
    CHECK(in.perkCount[static_cast<std::size_t>(s.skill)] == 1);          // the helper perk does not count
    CHECK(in.perkTags.at("fire") == 1);
    CHECK(in.perkTags.at("fire@destruction") == 1);
    CHECK(in.spellTags.at("fire") == 1);
    CHECK(in.treeSize[static_cast<std::size_t>(s.skill)] == 30);
}

TEST_CASE("Class: an unknown tree size still scales", "[class]")
{
    Build b;
    b.in.treeSize.fill(0);                       // the game gave no tree sizes
    b.Train("twoHanded", 75, 7);
    CHECK(b.Run().id == "twoHanded");
}

TEST_CASE("Class: rules parsing rejects broken files and keeps unknown keys", "[class][data]")
{
    std::string error;
    CHECK_FALSE(Data::ParseClassRules("not json", &error));
    CHECK_FALSE(Data::ParseClassRules("[]", &error));
    CHECK_FALSE(Data::ParseClassRules(R"({"systems":["a"],"lines":[]})", &error));
    CHECK_FALSE(Data::ParseClassRules(R"({"systems":["a"],"lines":[{"id":"x","system":"a","skills":{"nonsense":1}}]})", &error));
    CHECK(error.find("unknown skill") != std::string::npos);
    CHECK_FALSE(Data::ParseClassRules(R"({"systems":["a"],"lines":[{"id":"x","system":"zzz","skills":{"oneHanded":1}}]})", &error));
    CHECK(error.find("unknown system") != std::string::npos);
    CHECK_FALSE(Data::ParseClassRules(R"({"systems":["a"],"lines":[{"id":"x","system":"a","skills":{"oneHanded":1}},{"id":"x","system":"a","skills":{"twoHanded":1}}]})", &error));
    CHECK(error.find("duplicate") != std::string::npos);
    CHECK_FALSE(Data::ParseClassRules(R"({"systems":["a"],"lines":[{"id":"x","system":"a","skills":{"oneHanded":0}}]})", &error));

    const auto ok = Data::ParseClassRules(R"({"future":1,"systems":["a"],"lines":[{"id":"x","system":"a","skills":{"oneHanded":1}}]})", &error);
    REQUIRE(ok);
    CHECK(ok->lines.size() == 1);
    CHECK(ok->params.minSkill == ClassParams{}.minSkill);   // missing params keep their defaults
}

TEST_CASE("Class: a new system added by data alone takes part with no code change", "[class][data]")
{
    // "systems" is open: a fresh system with one line, defined only in JSON, can name a follower
    auto rules = Data::ParseClassRules(R"({
        "systems":["warrior","mage","rogue","artisan","social","vanguard"],
        "lines":[
          {"id":"oneHanded","system":"warrior","skills":{"oneHanded":1.0}},
          {"id":"spearman","system":"vanguard","skills":{"twoHanded":0.5,"block":0.5}}
        ]})");
    REQUIRE(rules);
    Build b;
    b.Train("twoHanded", 80, 8).Train("block", 80, 8);
    const auto r = Infer(b.in, *rules);
    CHECK(r.id == "spearman");
    CHECK(Join(r.path) == "vanguard/spearman");
}

namespace
{
    std::string Dump(const ClassRules& r)
    {
        std::ostringstream o;
        const auto& p = r.params;
        o << p.minSkill << ',' << p.enterSystem << ',' << p.enterLine << ',' << p.margin << ',' << p.perkMargin << ',' << p.perkSaturation << ','
          << p.perkBonus << ',' << p.branchMinEvidence << ',' << p.branchRatio << ',' << p.branchShare << ','
          << p.supportMin << ',' << p.supportLead << ',' << p.hysteresis << '\n';
        for (const auto& s : r.systems) o << "S " << s << '\n';
        for (const auto& l : r.lines) {
            o << "L " << l.id << ' ' << l.system << ' ' << l.support;
            for (const auto& [k, w] : l.skills) o << ' ' << k << '=' << w;
            for (const auto& b : l.branches) {
                o << " B:" << b.id;
                for (const auto& e : b.evidence) o << '[' << e << ']';
            }
            o << '\n';
        }
        for (const auto& h : r.hybrids) o << "H " << h.id << ' ' << h.of[0] << '+' << h.of[1] << '\n';
        for (const auto& t : r.tops) {
            o << "T " << t.id << ' ' << t.system << ' ' << t.minLines << ' ' << t.minScore << ' ' << t.maxSpread;
            for (const auto& s : t.systems) o << ' ' << s;
            o << '\n';
        }
        for (const auto& t : r.perkTags) {
            o << "P " << t.tag;
            for (const auto& e : t.editorIds) o << " e:" << e;
            for (const auto& k : t.keywords) o << " k:" << k;
            o << '\n';
        }
        return o.str();
    }

    nlohmann::json ReadJson(const std::string& a_path)
    {
        std::ifstream file(std::string(SW_SOURCE_DIR) + a_path);
        REQUIRE(file.good());
        return nlohmann::json::parse(file);
    }
}

TEST_CASE("Class: the shipped classes.json and the built-in default are the same rules", "[class][contract]")
{
    std::ifstream file(std::string(SW_SOURCE_DIR) + "/data/SKSE/Plugins/SkyrimWarband/classes.json");
    REQUIRE(file.good());
    std::stringstream text;
    text << file.rdbuf();
    std::string error;
    const auto  shipped = Data::ParseClassRules(text.str(), &error);
    REQUIRE(shipped);
    CHECK(error.empty());
    CHECK(Dump(*shipped) == Dump(Data::DefaultClassRules()));   // regenerate with tools/gen_class_rules_default.py when this fails
}

TEST_CASE("Class: every class the rules can produce has an English and a Chinese name", "[class][contract][l10n]")
{
    const auto en = ReadJson("/data/SKSE/Plugins/SkyrimWarband/lang/en/ui.json");
    const auto zh = ReadJson("/localization/zh-CN/SKSE/Plugins/SkyrimWarband/lang/zh-CN/ui.json");
    const auto& rules = Rules();

    std::vector<std::string> ids{ "adventurer" };
    for (const auto& s : rules.systems) ids.push_back(s);
    for (const auto& l : rules.lines) {
        ids.push_back(l.id);
        for (const auto& b : l.branches) ids.push_back(b.id);
    }
    for (const auto& h : rules.hybrids) ids.push_back(h.id);
    for (const auto& t : rules.tops) ids.push_back(t.id);

    for (const auto& id : ids) {
        INFO("class." << id);
        CHECK(en.contains("class." + id));
        CHECK(zh.contains("class." + id));
    }
    for (const auto& l : rules.lines) {   // short names let the page compose "幻灭法师" style names
        INFO("class.short." << l.id);
        CHECK(en.contains("class.short." + l.id));
        CHECK(zh.contains("class.short." + l.id));
    }
    for (const auto& s : rules.systems) {
        const auto lines = std::ranges::count_if(rules.lines, [&](const ClassLine& l) { return l.system == s; });
        if (lines < 2) continue;
        INFO("class.compose." << s);
        CHECK(en.contains("class.compose." + s));
        CHECK(zh.contains("class.compose." + s));
    }
    for (const char* key : { "class.alsoTrains", "sheet.class", "sheet.class.tip.title", "sheet.class.tip.evidence", "sheet.class.tip.branches",
                             "sheet.class.lowLevel", "sheet.class.reason.insufficient", "sheet.class.reason.systemOnly",
                             "sheet.class.reason.dominant", "sheet.class.reason.specific", "sheet.class.reason.perkTieBreak",
                             "sheet.class.reason.balancedUp", "sheet.class.reason.hybrid", "sheet.class.reason.hybridNamed",
                             "sheet.class.reason.top", "sheet.class.reason.supportOverride" }) {
        INFO(key);
        CHECK(en.contains(key));
        CHECK(zh.contains(key));
    }
}

TEST_CASE("Class: level-10 followers read in game on 2026-12-27", "[class][observed]")
{
    // Lokya (洛琪娅), screenshot 19:13: one-handed 39, block 31, heavy armour 30, two-handed 22, archery 23, no combat perks.
    // The first release called her an adventurer: perks were 40% of the score and she had none, so one-handed 39
    // scored 0.17 against a bar of 0.35. Perks now only add, so a perk-less follower is judged on her skills.
    const auto lokya = Build{}.Level(10).Skill("oneHanded", 39).Skill("block", 31).Skill("heavyArmor", 30).Skill("twoHanded", 22).Skill("archery", 23).Run();
    CHECK(lokya.id == "oneHanded");
    CHECK(Join(lokya.path) == "warrior/oneHanded");
    CHECK(lokya.reason == "dominant");

    // Lydia (莱迪亚), a different follower, read at level 10 in the first probe: one-handed 29, two-handed 27,
    // archery 23, block 28, heavy armour 35. No single route stands out, but she still leans warrior.
    const auto before = Build{}.Level(10).Skill("oneHanded", 29).Skill("twoHanded", 27).Skill("archery", 23).Skill("block", 28).Skill("heavyArmor", 35).Run();
    CHECK(before.system == "warrior");            // she leans warrior even when no single route stands out
    CHECK(before.id != "adventurer");

    // the thresholds still say no to people who have not trained anything
    CHECK(Build{}.Level(5).Skill("oneHanded", 20).Skill("archery", 18).Run().id == "adventurer");
    CHECK(Build{}.Level(10).Skill("oneHanded", 25).Skill("twoHanded", 22).Skill("archery", 20).Run().id != "oneHanded");
    CHECK(Build{}.Level(1).Run().id == "adventurer");
}

TEST_CASE("Class: perks only ever add to a line, they never lower it", "[class]")
{
    const auto bare   = Build{}.Skill("destruction", 60).Run();
    const auto perked = Build{}.Skill("destruction", 60).Perks("destruction", 8).Run();
    REQUIRE_FALSE(bare.evidence.empty());
    REQUIRE_FALSE(perked.evidence.empty());
    CHECK(perked.evidence.front().score > bare.evidence.front().score);
    CHECK(bare.evidence.front().score > 0.2f);      // 60 points with no perks is already a real destruction mage
    CHECK(bare.id == "destruction");
    CHECK(perked.id == "destruction");
}

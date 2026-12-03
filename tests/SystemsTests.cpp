#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <fstream>
#include <set>

#include "Helpers.h"
#include "domain/MemberId.h"
#include "domain/Names.h"
#include "domain/PostSystem.h"
#include "domain/RankSystem.h"

using namespace SW;
using namespace SW::Domain;

TEST_CASE("Posts: one post per member, grade", "[posts]")
{
    Tests::Fixture   fx;
    ValidationReport report;
    const auto       roster = fx.Build(report);
    PostSystem       posts(roster);

    CHECK(posts.PostOf("a")->post == "dept.head");
    CHECK(posts.PostOf("c") == nullptr);
    CHECK(posts.GradeOf("c") == PostGrade::Unassigned);
    CHECK(posts.GradeOf("a") == PostGrade::Department);
    CHECK(roster.FindMember("d")->status == MemberStatus::NotJoined);   // v0.2 "designate" is read as not joined
}

TEST_CASE("Headcount: filled posts of the establishment", "[posts]")
{
    Tests::Fixture fx;
    fx.posts["posts"].push_back({ { "id", "dept.extra" }, { "unit", "dept" }, { "name", "Extra" } });
    fx.posts["posts"].push_back({ { "id", "dept.side" }, { "unit", "dept" }, { "name", "Side duty" }, { "auxiliary", true } });
    ValidationReport report;
    const auto       roster = fx.Build(report);
    PostSystem       posts(roster);

    const auto count = posts.CountOf("hq");
    CHECK(count.total == 4);
    CHECK(count.filled == 3);
    CHECK(posts.ChiefOf("dept")->id == "a");
    CHECK(posts.Root()->id == "hq");
}

TEST_CASE("Etiquette order: rank, time in rank, join date, id", "[ranks]")
{
    Tests::Fixture fx;
    fx.grants["grants"] = nlohmann::json::parse(R"([
        { "member": "a", "rank": "R8", "since": "4E201-05-01" },
        { "member": "b", "rank": "R8", "since": "4E201-04-01" },
        { "member": "c", "rank": "R9" } ])");
    ValidationReport report;
    const auto       roster = fx.Build(report);
    RankSystem       ranks(roster);

    std::vector<const Member*> list;
    for (const auto& m : roster.members) {
        list.push_back(&m);
    }
    std::ranges::sort(list, [&](const Member* l, const Member* r) { return ranks.EtiquetteLess(*l, *r); });
    CHECK(list[0]->id == "c");
    CHECK(list[1]->id == "b");
    CHECK(list[2]->id == "a");
    CHECK(list[3]->id == "d");  // unranked last
    CHECK(RankSystem::TitleKey("R8") == "rank.R8");
}

TEST_CASE("The default preset is the generic structure with the Commander only", "[preset]")
{
    ValidationReport report;
    const auto       roster = Data::LoadPreset(Tests::DataDir(), "default", report);
    for (const auto& issue : report.issues) {
        if (issue.severity == Severity::Error || issue.severity == Severity::Warning) {
            FAIL_CHECK(issue.code << " " << issue.where << ": " << issue.message);
        }
    }
    CHECK(roster.members.size() == 1);
    CHECK(roster.ladder.size() == 9);
    CHECK(roster.units.size() == 18);
    CHECK(roster.posts.size() == 30);
    CHECK(roster.FindUnit("dragonguard") == nullptr);

    RankSystem ranks(roster);
    PostSystem posts(roster);
    CHECK(ranks.RankOf("commander")->code == "R9");
    CHECK(posts.ChiefOf("hq")->id == "commander");
    CHECK(posts.ChiefOf("admin") == nullptr);
    CHECK(posts.CountOf("hq").total == 29);   // establishment (the reserve is not counted)
    CHECK(posts.CountOf("admin").total == 7);
    for (int n = 1; n <= 6; ++n) {
        const auto squad = "squad" + std::to_string(n);
        CHECK(posts.OwnCountOf(squad).total == 3);
        CHECK(roster.FindPost(squad + ".guard")->chief);
        CHECK(roster.FindUnit(squad)->parent == (n <= 3 ? "regiment" : "regiment2"));
    }
    CHECK(roster.FindPost("reserve.reservist")->slots == 8);
    CHECK(roster.FindPost("reserve.reservist")->auxiliary);

    // numbers: unique, below the type codes, retired numbers never reused; every post has a known type
    const std::set<int> retired{ 7, 8, 10, 12, 13, 14, 16, 17, 18, 19, 21, 22, 23, 24, 26, 27, 28, 30, 31 };
    std::set<int>       nums;
    for (const auto& p : roster.posts) {
        CHECK(p.num >= 1);
        CHECK(p.num < 100);
        CHECK(nums.insert(p.num).second);
        CHECK_FALSE(retired.contains(p.num));
        CHECK(Names::IsPostType(p.type));
    }
    CHECK(roster.FindPost("intel.head")->num == 9);
    CHECK(roster.FindPost("detachment.attache")->num == 29);
    CHECK(roster.FindPost("squad1.mage")->num == 15);
}

TEST_CASE("Chinese names exist for every unit and post, and only for those", "[preset][l10n]")
{
    ValidationReport report;
    const auto       roster = Data::LoadPreset(Tests::DataDir(), "default", report);
    std::ifstream    file(Tests::SourceDir() / "localization" / "zh-CN" / "SKSE" / "Plugins" / "SkyrimWarband" / "lang" / "zh-CN" / "data.json");
    const auto       zh = nlohmann::json::parse(file);
    for (const auto& u : roster.units) {
        CHECK(zh.contains("unit." + u.id + ".name"));
    }
    for (const auto& p : roster.posts) {
        CHECK(zh.contains("post." + p.id + ".name"));
    }
    for (const auto& [key, value] : zh.items()) {
        if (key.starts_with("unit.")) {
            CHECK(roster.FindUnit(key.substr(5, key.size() - 10)) != nullptr);
        } else if (key.starts_with("post.")) {
            CHECK(roster.FindPost(key.substr(5, key.size() - 10)) != nullptr);
        }
    }
}

TEST_CASE("Report dialogue: one introduction per post and per post type, personal lines by identity", "[preset][dialogue]")
{
    ValidationReport report;
    const auto       roster = Data::LoadPreset(Tests::DataDir(), "default", report);
    CHECK_FALSE(report.Has("V13"));

    std::ifstream file(Tests::SourceDir() / "esp" / "src" / "plugin.json");
    const auto    spec = nlohmann::json::parse(file);
    const auto&   intro = spec["topics"][0];
    const auto&   persona = spec["topics"][1];
    REQUIRE(intro["edid"] == "SW_ReportTopic");
    REQUIRE(persona["edid"] == "SW_ReportPersona");

    // every post except the Commander's has an introduction checking its number; every type except "commander"
    // one checking its code (posts without a number); the unassigned fallback last
    std::set<int>         covered;
    std::set<std::string> types;
    std::set<int>         ids;
    for (const auto& r : intro["responses"]) {
        CHECK(r["linkTo"] == "SW_ReportPersona");
        const int id = std::stoi(r["id"].get<std::string>(), nullptr, 16);
        CHECK(ids.insert(id).second);
        CHECK(((id >= 0x840 && id <= 0x85F) || (id >= 0x940 && id <= 0x9FF)));
        const auto key = r["key"].get<std::string>();
        for (const auto& c : r["conditions"]) {
            if (c["form"] != "SW_Post") continue;
            const int value = c["value"].get<int>();
            covered.insert(value);
            if (key.starts_with("intro.type.")) {
                const auto type = key.substr(11);
                CHECK(Names::PostTypeCode(type) == value);
                CHECK(Names::IsPostType(type));
                types.insert(type);
            } else {
                const auto* post = roster.FindPost(r["post"].get<std::string>());
                REQUIRE(post);
                CHECK(value == post->num);
            }
        }
    }
    for (const auto& p : roster.posts) {
        if (p.grade != PostGrade::Supreme) {
            CHECK(covered.contains(p.num));
        }
    }
    for (const auto& t : Names::kPostTypes) {
        if (t.name != "commander") {
            CHECK(types.contains(std::string(t.name)));
        }
    }
    CHECK(intro["responses"].back()["key"] == "intro.unassigned");

    // personal lines: one per identity faction in report_lines.json, generic last
    std::ifstream linesFile(Tests::SourceDir() / "esp" / "src" / "report_lines.json");
    const auto    lines = nlohmann::json::parse(linesFile);
    CHECK(persona["responses"].size() == lines["persona"].size() + 1);
    CHECK(persona["responses"].back()["key"] == "persona.generic");
    // every identity used by the Prussia plan has a faction in the plugin
    const auto plan = Tests::Prussia();
    for (const auto& pm : plan.members) {
        if (pm.member.identityFaction.empty()) continue;
        CHECK(std::ranges::any_of(spec["factions"], [&](const nlohmann::json& f) { return f["edid"] == pm.member.identityFaction; }));
    }
}

namespace
{
    const nlohmann::json& Topic(const nlohmann::json& a_spec, std::string_view a_edid)
    {
        for (const auto& t : a_spec["topics"]) {
            if (t["edid"].get<std::string>() == a_edid) {
                return t;
            }
        }
        FAIL("topic not found: " << a_edid);
        static const nlohmann::json none;
        return none;
    }

    bool HasCondition(const nlohmann::json& a_response, std::string_view a_func, std::string_view a_form, int a_value)
    {
        for (const auto& c : a_response["conditions"]) {
            if (c["func"].get<std::string>() == a_func && c.value("form", "") == a_form && c.value("value", -999) == a_value && c.value("op", "==") == "==") {
                return true;
            }
        }
        return false;
    }
}

TEST_CASE("Serana: identity faction and the not-joined line", "[preset][dialogue]")
{
    const auto plan = Tests::Prussia();
    const auto it = std::ranges::find_if(plan.members, [](const PlanMember& m) { return m.member.id == "serana"; });
    REQUIRE(it != plan.members.end());
    const auto* serana = &it->member;
    CHECK(serana->identityFaction == "SW_ID_Serana");
    CHECK(serana->status == MemberStatus::NotJoined);
    CHECK(serana->plannedPost == "staff.chief");

    std::ifstream file(std::filesystem::path(SW_SOURCE_DIR) / "esp" / "src" / "plugin.json");
    const auto    spec = nlohmann::json::parse(file);
    bool          faction = false;
    for (const auto& f : spec["factions"]) {
        faction |= f["edid"] == "SW_ID_Serana" && f["id"] == "0x81B";
    }
    CHECK(faction);

    const auto& topic = Topic(spec, "SW_NotJoinedTopic");
    CHECK(topic.value("kind", "custom") == "custom");
    CHECK(topic["branch"]["edid"] == "SW_NotJoinedBranch");
    CHECK_FALSE(topic["prompt"]["en"].get<std::string>().empty());
    CHECK_FALSE(topic["prompt"]["zh"].get<std::string>().empty());
    REQUIRE(topic["responses"].size() == 1);
    const auto& line = topic["responses"][0];
    CHECK(HasCondition(line, "GetInFaction", "SW_ID_Serana", 1));
    CHECK(HasCondition(line, "GetInFaction", "SW_Warband", 0));
    CHECK_FALSE(line["text"]["en"].get<std::string>().empty());
    CHECK_FALSE(line["text"]["zh"].get<std::string>().empty());
}

TEST_CASE("Greetings: three rank tiers behind SW_HelloChance, off by default", "[dialogue]")
{
    std::ifstream file(std::filesystem::path(SW_SOURCE_DIR) / "esp" / "src" / "plugin.json");
    const auto    spec = nlohmann::json::parse(file);

    bool global = false;
    for (const auto& g : spec["globals"]) {
        global |= g["edid"] == "SW_HelloChance" && g.value("type", "") == "short" && g.value("value", -1) == 0;
    }
    CHECK(global);

    const auto& topic = Topic(spec, "SW_HelloTopic");
    CHECK(topic["kind"] == "hello");
    REQUIRE(topic["responses"].size() == 3);
    // every SW_Rank value 0..19 (rank level 1..20) matches exactly one tier
    std::array<int, 20> hits{};
    for (const auto& r : topic["responses"]) {
        CHECK(HasCondition(r, "GetInFaction", "SW_Warband", 1));
        bool chance = false;
        int  lo = 0, hi = 127;
        for (const auto& c : r["conditions"]) {
            if (c["func"] == "GetRandomPercent") {
                chance = c.value("op", "") == "<" && c.value("valueGlobal", "") == "SW_HelloChance";
            }
            if (c["func"] == "GetFactionRank" && c["form"] == "SW_Rank") {
                const auto op = c.value("op", "==");
                const int  v = c["value"].get<int>();
                if (op == ">=") lo = std::max(lo, v);
                if (op == "<=") hi = std::min(hi, v);
            }
        }
        CHECK(chance);
        bool random = false;
        for (const auto& flag : r["flags"]) {
            random |= flag == "random";
        }
        CHECK(random);
        CHECK_FALSE(r["text"]["en"].get<std::string>().empty());
        CHECK_FALSE(r["text"]["zh"].get<std::string>().empty());
        for (int v = 0; v < 20; ++v) {
            hits[v] += v >= lo && v <= hi ? 1 : 0;
        }
    }
    for (int v = 0; v < 20; ++v) {
        CHECK(hits[v] == 1);
    }
}

TEST_CASE("V13 duplicate post numbers are rejected", "[validation]")
{
    Tests::Fixture fx;
    fx.posts["posts"][0]["num"] = 5;
    fx.posts["posts"][1]["num"] = 5;
    fx.posts["posts"][2]["num"] = 200;
    ValidationReport report;
    const auto       roster = fx.Build(report);
    CHECK(report.Count(Severity::Error) == 2);
    CHECK(roster.FindPost("dept.clerk")->num == 0);
    CHECK(roster.FindPost("dept.scout")->num == 0);
}
TEST_CASE("v0.31: nine Lore ranks and their badges", "[ranks]")
{
    struct Case { int level; RankCategory category; const char* badge; };
    constexpr Case cases[] = {
        { 1, RankCategory::Enlisted, "|" },
        { 2, RankCategory::Enlisted, "||" },
        { 3, RankCategory::Nco, "^" },
        { 4, RankCategory::Nco, "^^" },
        { 5, RankCategory::Officer, "o" },
        { 6, RankCategory::Officer, "oo" },
        { 7, RankCategory::SeniorOfficer, "O" },
        { 8, RankCategory::SeniorOfficer, "OO" },
        { 9, RankCategory::Supreme, "***" },
    };
    for (const auto& c : cases) {
        RankDef r{ .code = "R" + std::to_string(c.level), .level = c.level, .category = c.category };
        CHECK(RankSystem::Badge(r) == c.badge);
    }
    // A malformed level must never build a huge string.
    RankDef bad{ .code = "R7", .level = -100, .category = RankCategory::SeniorOfficer };
    CHECK(RankSystem::Badge(bad) == "O");
}

TEST_CASE("v0.31: 13-rank codes map onto the nine-rank ladder", "[ranks][migration]")
{
    CHECK(RankSystem::LoreRank("R13") == "R9");
    CHECK(RankSystem::LoreRank("R12") == "R8");
    CHECK(RankSystem::LoreRank("R11") == "R7");
    CHECK(RankSystem::LoreRank("R10") == "R7");
    CHECK(RankSystem::LoreRank("R9") == "R6");
    CHECK(RankSystem::LoreRank("R8") == "R5");
    CHECK(RankSystem::LoreRank("R7") == "R4");
    CHECK(RankSystem::LoreRank("R6") == "R3");
    CHECK(RankSystem::LoreRank("R5") == "R3");
    CHECK(RankSystem::LoreRank("R4") == "R2");
    CHECK(RankSystem::LoreRank("R3") == "R2");
    CHECK(RankSystem::LoreRank("R2") == "R1");
    CHECK(RankSystem::LoreRank("R1").empty());
    CHECK(RankSystem::LoreRank("R99").empty());
}

TEST_CASE("Member ids come from ASCII letters, with a form-id fallback and no collisions", "[members]")
{
    Roster roster;
    CHECK(MakeMemberId(roster, "Jenassa", 0x1A672) == "jenassa");
    CHECK(MakeMemberId(roster, "Lydia the Housecarl", 0) == "lydiathehousecarl");
    CHECK(MakeMemberId(roster, "简拉萨", 0x0B9982) == "npc0b9982");     // no ASCII letters at all
    CHECK(MakeMemberId(roster, "", 0xABC) == "npc000abc");

    Member taken;
    taken.id = "jenassa";
    roster.members.push_back(taken);
    taken.id = "jenassa2";
    roster.members.push_back(taken);
    roster.RebuildIndexes();
    CHECK(MakeMemberId(roster, "Jenassa", 1) == "jenassa3");              // never reuses an id
}

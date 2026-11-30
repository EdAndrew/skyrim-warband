#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <set>

#include "Helpers.h"
#include "domain/PostSystem.h"
#include "domain/RankSystem.h"

using namespace SW;
using namespace SW::Domain;

TEST_CASE("Posts: one post per member, grade, not arrived", "[posts]")
{
    Tests::Fixture   fx;
    ValidationReport report;
    const auto       roster = fx.Build(report);
    PostSystem       posts(roster);

    CHECK(posts.PostOf("a")->post == "dept.head");
    CHECK(posts.PostOf("c") == nullptr);
    CHECK(posts.GradeOf("c") == PostGrade::Unassigned);
    CHECK(posts.GradeOf("a") == PostGrade::Department);
    CHECK_FALSE(posts.InPost(*posts.PostOf("d")));  // designate member holds a post but has not arrived
}

TEST_CASE("Headcount: filled and not arrived", "[posts]")
{
    Tests::Fixture fx;
    fx.posts["posts"].push_back({ { "id", "dept.extra" }, { "unit", "dept" }, { "name", "Extra" } });
    fx.posts["posts"].push_back({ { "id", "dept.side" }, { "unit", "dept" }, { "name", "Side duty" }, { "auxiliary", true } });
    ValidationReport report;
    const auto       roster = fx.Build(report);
    PostSystem       posts(roster);

    const auto count = posts.CountOf("hq");
    CHECK(count.total == 4);
    CHECK(count.filled == 2);
    CHECK(count.notArrived == 1);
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
    CHECK(RankSystem::TitleKey("R8", "B") == "rank.B.R8");
}

TEST_CASE("The default preset loads without errors", "[preset]")
{
    ValidationReport report;
    const auto       roster = Data::LoadPreset(Tests::DataDir(), "default", report);
    for (const auto& issue : report.issues) {
        if (issue.severity == Severity::Error || issue.severity == Severity::Warning) {
            FAIL_CHECK(issue.code << " " << issue.where << ": " << issue.message);
        }
    }
    CHECK(roster.members.size() == 26);
    CHECK(roster.ladder.size() == 13);

    RankSystem ranks(roster);
    PostSystem posts(roster);
    CHECK(posts.PostOf("sofia")->post == "intel.head");
    CHECK(ranks.RankOf("altair")->code == "R9");
    CHECK(ranks.RankOf("serana")->code == "R12");
    CHECK(posts.PostOf("serana")->post == "staff.chief");
    CHECK_FALSE(posts.InPost(*posts.PostOf("serana")));
    CHECK(posts.ChiefOf("hq")->id == "commander");
    CHECK(posts.ChiefOf("admin") == nullptr);     // President of the Council: vacant, the Commander commands directly
    CHECK(posts.ChiefOf("regiment") == nullptr);  // Regiment Commander: vacant
    CHECK(posts.OwnCountOf("squad2").notArrived == 3);
    CHECK(posts.OwnCountOf("squad2").filled == 1);
    for (const auto& m : roster.members) {
        CHECK(std::ranges::count(roster.assignments, m.id, &Assignment::member) <= 1);
    }
}
TEST_CASE("Report dialogue: one introduction per post, personal lines by identity", "[preset][dialogue]")
{
    ValidationReport report;
    const auto       roster = Data::LoadPreset(Tests::DataDir(), "default", report);
    CHECK_FALSE(report.Has("V13"));
    std::set<int> nums;
    for (const auto& p : roster.posts) {
        CHECK(p.num >= 1);
        CHECK(p.num <= 127);
        CHECK(nums.insert(p.num).second);
    }

    std::ifstream file(std::filesystem::path(SW_SOURCE_DIR) / "esp" / "src" / "plugin.json");
    const auto    spec = nlohmann::json::parse(file);
    const auto&   intro = spec["topics"][0];
    const auto&   persona = spec["topics"][1];
    REQUIRE(intro["edid"] == "SW_ReportTopic");
    REQUIRE(persona["edid"] == "SW_ReportPersona");

    // every post except the Commander's has an introduction checking its number; plus the unassigned fallback last
    std::set<int> covered;
    for (const auto& r : intro["responses"]) {
        CHECK(r["linkTo"] == "SW_ReportPersona");
        for (const auto& c : r["conditions"]) {
            if (c["form"] == "SW_Post") {
                const auto* post = roster.FindPost(r["post"].get<std::string>());
                REQUIRE(post);
                CHECK(c["value"].get<int>() == post->num);
                covered.insert(post->num);
            }
        }
    }
    for (const auto& p : roster.posts) {
        if (p.grade != PostGrade::Supreme) {
            CHECK(covered.contains(p.num));
        }
    }
    CHECK(intro["responses"].back()["key"] == "intro.unassigned");

    // personal lines: one per identity faction of the preset, generic last
    int identities = 0;
    for (const auto& m : roster.members) {
        identities += m.identityFaction.empty() ? 0 : 1;
    }
    CHECK(static_cast<int>(persona["responses"].size()) == identities + 1);
    CHECK(persona["responses"].back()["key"] == "persona.generic");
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
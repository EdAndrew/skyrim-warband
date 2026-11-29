#include <catch2/catch_test_macros.hpp>

#include "Helpers.h"
#include "domain/PostSystem.h"
#include "domain/RankSystem.h"

using namespace SW;
using namespace SW::Domain;

TEST_CASE("Rank fit compares the member's rank with the post range", "[posts]")
{
    Tests::Fixture   fx;
    ValidationReport report;
    const auto       roster = fx.Build(report);
    RankSystem       ranks(roster);
    PostSystem       posts(roster, ranks);

    CHECK(posts.FitOf(*posts.PrimaryOf("a")) == RankFit::UnderRanked);  // R8 as director (R9-R11)
    CHECK(posts.FitOf(*posts.PrimaryOf("b")) == RankFit::OverRanked);   // R8 as clerk (R1-R7)
    CHECK(posts.PrimaryOf("c") == nullptr);
    CHECK(posts.GradeOf("c") == PostGrade::Unassigned);
    CHECK(posts.GradeOf("a") == PostGrade::Department);
}

TEST_CASE("Headcount counts establishment posts recursively", "[posts]")
{
    Tests::Fixture fx;
    fx.posts["posts"].push_back({ { "id", "dept.extra" }, { "unit", "dept" }, { "name", "Extra" } });
    fx.posts["posts"].push_back({ { "id", "dept.side" }, { "unit", "dept" }, { "name", "Side duty" }, { "auxiliary", true } });
    fx.assignments["assignments"].push_back({ { "member", "c" }, { "post", "dept.extra" }, { "mode", "designate" } });
    ValidationReport report;
    const auto       roster = fx.Build(report);
    RankSystem       ranks(roster);
    PostSystem       posts(roster, ranks);

    const auto count = posts.CountOf("hq");
    CHECK(count.total == 3);
    CHECK(count.filled == 2);
    CHECK(count.designated == 1);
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
    CHECK(list[0]->id == "c");  // highest rank
    CHECK(list[1]->id == "b");  // same rank, earlier in rank
    CHECK(list[2]->id == "a");
    CHECK(RankSystem::TitleKey("R8", "B") == "rank.B.R8");
}

TEST_CASE("The default preset loads without errors", "[preset]")
{
    ValidationReport report;
    const auto       roster = Data::LoadPreset(Tests::DataDir(), "default", report);
    for (const auto& issue : report.issues) {
        if (issue.severity == Severity::Error) {
            FAIL_CHECK(issue.code << " " << issue.where << ": " << issue.message);
        }
    }
    CHECK(roster.members.size() == 26);
    CHECK(roster.ladder.size() == 13);

    RankSystem ranks(roster);
    PostSystem posts(roster, ranks);
    // the two cases highlighted in the requirements (docs/01 2.2.4)
    CHECK(posts.FitOf(*posts.PrimaryOf("sofia")) == RankFit::UnderRanked);
    CHECK(posts.FitOf(*posts.PrimaryOf("ashe")) == RankFit::OverRanked);
    CHECK(posts.FitOf(*posts.PrimaryOf("altair")) == RankFit::OverRanked);
    CHECK(ranks.GrantOf("altair")->type == RankType::Honorary);
    CHECK(posts.PrimaryOf("serana")->mode == AssignmentMode::Designate);
    CHECK(posts.GradeOf("yuki") == PostGrade::Soldier);
    CHECK(posts.ChiefOf("hq")->id == "commander");
    CHECK(ranks.RankOf("serana")->code == "R12");
    CHECK(posts.OwnCountOf("squad2").designated == 3);
    CHECK(posts.OwnCountOf("squad2").filled == 1);
}
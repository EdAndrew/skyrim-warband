#include <catch2/catch_test_macros.hpp>

#include "Helpers.h"

using namespace SW;
using namespace SW::Domain;

TEST_CASE("A valid fixture produces no errors", "[validation]")
{
    Tests::Fixture   fx;
    ValidationReport report;
    const auto       roster = fx.Build(report);
    CHECK(report.Count(Severity::Error) == 0);
    CHECK(roster.members.size() == 3);
    CHECK(roster.FindPost("dept.head")->range.min == 9);
}

TEST_CASE("V01 missing document is reported", "[validation]")
{
    Tests::Fixture   fx;
    ValidationReport report;
    const auto roster = Data::Build({ &fx.ladder, nullptr, &fx.units, &fx.posts, &fx.assignments, &fx.grants }, report);
    CHECK(report.Has("V01"));
    CHECK(roster.members.empty());
    CHECK(roster.assignments.empty());  // V03: every assignment refers to an unknown member
}

TEST_CASE("V02 duplicate ids keep the first record", "[validation]")
{
    Tests::Fixture fx;
    fx.members["members"].push_back({ { "id", "a" }, { "name", "Duplicate" } });
    ValidationReport report;
    const auto       roster = fx.Build(report);
    CHECK(report.Has("V02"));
    CHECK(roster.FindMember("a")->name == "A");
}

TEST_CASE("V03 dangling references are dropped", "[validation]")
{
    Tests::Fixture fx;
    fx.assignments["assignments"].push_back({ { "member", "ghost" }, { "post", "dept.clerk" } });
    fx.assignments["assignments"].push_back({ { "member", "c" }, { "post", "nowhere" } });
    fx.grants["grants"].push_back({ { "member", "c" }, { "rank", "R99" } });
    fx.posts["posts"].push_back({ { "id", "orphan" }, { "unit", "missing" }, { "name", "X" } });
    ValidationReport report;
    const auto       roster = fx.Build(report);
    CHECK(report.Count(Severity::Error) == 4);
    CHECK(roster.assignments.size() == 2);
    CHECK(roster.grants.size() == 2);
    CHECK(roster.FindPost("orphan") == nullptr);
}

TEST_CASE("V04 cycles and extra roots are repaired", "[validation]")
{
    Tests::Fixture fx;
    fx.units["units"].push_back({ { "id", "x" }, { "parent", "y" } });
    fx.units["units"].push_back({ { "id", "y" }, { "parent", "x" } });
    fx.units["units"].push_back({ { "id", "root2" }, { "parent", "" } });
    ValidationReport report;
    const auto       roster = fx.Build(report);
    CHECK(report.Has("V04"));
    CHECK(roster.FindUnit("root2")->parent == "hq");
    // after repair every unit reaches the root without looping
    for (const auto& unit : roster.units) {
        int         steps = 0;
        std::string current = unit.parent;
        while (!current.empty() && steps < 20) {
            current = roster.FindUnit(current)->parent;
            ++steps;
        }
        CHECK(steps < 20);
    }
}

TEST_CASE("V05 invalid form references are reported", "[validation]")
{
    Tests::Fixture fx;
    fx.members["members"][0]["forms"] = { "Good.esp|0x000800", "broken" };
    ValidationReport report;
    const auto       roster = fx.Build(report);
    CHECK(report.Has("V05"));
    CHECK(roster.FindMember("a")->forms.size() == 1);
}

TEST_CASE("V06 a second primary post becomes concurrent", "[validation]")
{
    Tests::Fixture fx;
    fx.assignments["assignments"].push_back({ { "member", "a" }, { "post", "dept.clerk" } });
    ValidationReport report;
    const auto       roster = fx.Build(report);
    CHECK(report.Has("V06"));
    CHECK(roster.assignments.back().mode == AssignmentMode::Concurrent);
    CHECK_FALSE(roster.assignments.back().primary);
}

TEST_CASE("V07 too many holders is a warning", "[validation]")
{
    Tests::Fixture fx;
    fx.assignments["assignments"].push_back({ { "member", "c" }, { "post", "dept.clerk" } });
    ValidationReport report;
    (void)fx.Build(report);
    CHECK(report.Has("V07"));
    CHECK(report.Count(Severity::Error) == 0);
}

TEST_CASE("V08 invalid rank ranges disable the range check", "[validation]")
{
    Tests::Fixture fx;
    fx.posts["posts"][0]["rankRange"] = { "R11", "R9" };
    fx.posts["posts"][1]["rankRange"] = { "R1", "R42" };
    ValidationReport report;
    const auto       roster = fx.Build(report);
    CHECK(report.Count(Severity::Error) == 2);
    CHECK(roster.FindPost("dept.head")->range.Empty());
    CHECK(roster.FindPost("dept.clerk")->range.Empty());
}

TEST_CASE("V09 the last rank grant wins", "[validation]")
{
    Tests::Fixture fx;
    fx.grants["grants"].push_back({ { "member", "a" }, { "rank", "R9" } });
    ValidationReport report;
    const auto       roster = fx.Build(report);
    CHECK(report.Has("V09"));
    REQUIRE(roster.grants.size() == 2);
    CHECK(std::ranges::find_if(roster.grants, [](const RankGrant& g) { return g.member == "a"; })->rank == "R9");
}

TEST_CASE("V10 active member without a post is informational", "[validation]")
{
    Tests::Fixture   fx;
    ValidationReport report;
    (void)fx.Build(report);
    CHECK(report.Has("V10"));  // member c
}

TEST_CASE("V11 unknown enum values fall back to defaults", "[validation]")
{
    Tests::Fixture fx;
    fx.assignments["assignments"][0]["mode"] = "temporary";
    ValidationReport report;
    const auto       roster = fx.Build(report);
    CHECK(report.Has("V11"));
    CHECK(roster.assignments.front().mode == AssignmentMode::Formal);
}

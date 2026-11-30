#include <catch2/catch_test_macros.hpp>

#include "Helpers.h"
#include "data/StateCodec.h"
#include "domain/PostSystem.h"
#include "domain/RankSystem.h"
#include "domain/State.h"

using namespace SW;
using namespace SW::Domain;

namespace
{
    const GameDate kDay1{ 10.5f, 201, 7, 17 };

    Roster DefaultPreset()
    {
        ValidationReport report;
        auto             preset = Data::LoadPreset(Tests::DataDir(), "default", report);
        REQUIRE(report.Count(Severity::Error) == 0);
        return preset;
    }
}

TEST_CASE("Initial state copies the preset under order No. 1", "[state]")
{
    const auto preset = DefaultPreset();
    const auto state = InitialState(preset, kDay1, "default", "0.1.0");

    REQUIRE(state.orders.size() == 1);
    CHECK(state.orders[0].number == 1);
    CHECK(state.orders[0].kind == OrderKind::Founding);
    CHECK(state.nextOrder == 2);
    CHECK(state.members.size() == preset.members.size());
    CHECK(state.assignments.size() == preset.assignments.size());
    CHECK(state.grants.size() == preset.grants.size());
    CHECK(state.postHistory.size() == preset.assignments.size());
    CHECK(state.rankHistory.size() == preset.grants.size());
    for (const auto& g : state.grants) {
        CHECK(g.sinceDays == kDay1.days);
    }
    CHECK(state.FindMember("sofia")->joined.has_value());
    CHECK_FALSE(state.FindMember("serana")->joined.has_value());  // designate, not joined yet
}

TEST_CASE("Composed roster equals the preset before any change", "[state]")
{
    const auto       preset = DefaultPreset();
    const auto       state = InitialState(preset, kDay1, "default", "0.1.0");
    ValidationReport report;
    const auto       roster = Compose(preset, state, report);

    CHECK(report.Count(Severity::Error) == 0);
    CHECK(roster.members.size() == preset.members.size());
    RankSystem ranks(roster);
    PostSystem posts(roster, ranks);
    CHECK(posts.FitOf(*posts.PrimaryOf("sofia")) == RankFit::UnderRanked);
    CHECK(ranks.RankOf("serana")->code == "R12");
    CHECK(posts.OwnCountOf("squad2").designated == 3);
}

TEST_CASE("Compose applies state changes and extra members", "[state]")
{
    const auto preset = DefaultPreset();
    auto       state = InitialState(preset, kDay1, "default", "0.1.0");

    // Sofia appointed formally; a new member enlisted in game
    for (auto& a : state.assignments) {
        if (a.member == "sofia" && a.post == "intel.head") {
            a.mode = AssignmentMode::Formal;
        }
    }
    Member lucia;
    lucia.id = "lucia";
    lucia.name = "Lucia";
    lucia.forms.push_back({ "Skyrim.esm", 0x0001A6A5 });
    state.extraMembers.push_back(lucia);
    state.members.push_back({ "lucia", MemberStatus::Active, kDay1, std::nullopt });

    ValidationReport report;
    const auto       roster = Compose(preset, state, report);
    CHECK(report.Count(Severity::Error) == 0);
    CHECK(roster.FindMember("lucia") != nullptr);
    CHECK(roster.FindMember("lucia")->status == MemberStatus::Active);
    RankSystem ranks(roster);
    PostSystem posts(roster, ranks);
    CHECK(posts.PrimaryOf("sofia")->mode == AssignmentMode::Formal);
    CHECK(posts.PrimaryOf("lucia") == nullptr);  // unassigned
}

TEST_CASE("Members missing from the state are not joined", "[state]")
{
    const auto preset = DefaultPreset();
    auto       state = InitialState(preset, kDay1, "default", "0.1.0");
    std::erase_if(state.members, [](const MemberState& m) { return m.id == "toccata"; });
    std::erase_if(state.assignments, [](const Assignment& a) { return a.member == "toccata"; });

    ValidationReport report;
    const auto       roster = Compose(preset, state, report);
    CHECK(roster.FindMember("toccata")->status == MemberStatus::NotJoined);
}

TEST_CASE("New preset members can be merged under one order", "[state]")
{
    const auto preset = DefaultPreset();
    auto       state = InitialState(preset, kDay1, "default", "0.1.0");
    std::erase_if(state.members, [](const MemberState& m) { return m.id == "yuki" || m.id == "auri"; });
    std::erase_if(state.assignments, [](const Assignment& a) { return a.member == "yuki" || a.member == "auri"; });
    std::erase_if(state.grants, [](const RankGrant& g) { return g.member == "yuki" || g.member == "auri"; });

    CHECK(NewPresetMembers(preset, state).size() == 2);
    const GameDate day2{ 20.0f, 201, 8, 1 };
    CHECK(MergeNewMembers(state, preset, day2) == 2);
    CHECK(NewPresetMembers(preset, state).empty());
    CHECK(state.orders.back().number == 2);
    CHECK(state.orders.back().kind == OrderKind::MergePreset);
    CHECK(MergeNewMembers(state, preset, day2) == 0);  // idempotent
}

TEST_CASE("Codec round-trips the whole state", "[codec]")
{
    const auto preset = DefaultPreset();
    auto       state = InitialState(preset, kDay1, "default", "0.1.0");
    Member     extra;
    extra.id = "lucia";
    extra.name = "Lucia";
    extra.nexusId = 12345;
    extra.forms.push_back({ "Skyrim.esm", 0x0001A6A5 });
    state.extraMembers.push_back(extra);
    state.members.push_back({ "lucia", MemberStatus::Left, kDay1, GameDate{ 30.0f, 201, 9, 2 } });
    state.IssueOrder(kDay1, OrderKind::Discharge, { { "member", "lucia" } });
    state.rankHistory.push_back({ 2, kDay1, "auri", "R4", "R5", RankType::Regular, ChangeKind::Promoted });

    const auto       text = Data::Encode(state);
    WarbandState     back;
    ValidationReport report;
    REQUIRE(Data::Decode(text, back, report) == Data::DecodeResult::Ok);
    CHECK(report.issues.empty());
    CHECK(back.extraMembers == state.extraMembers);
    CHECK(back.members == state.members);
    CHECK(back.assignments == state.assignments);
    CHECK(back.grants == state.grants);
    CHECK(back.orders == state.orders);
    CHECK(back.postHistory == state.postHistory);
    CHECK(back.rankHistory == state.rankHistory);
    CHECK(back.nextOrder == state.nextOrder);
    CHECK(back == state);
    CHECK(Data::Encode(back) == text);
}

TEST_CASE("Codec rejects broken or future data without throwing", "[codec]")
{
    WarbandState     state;
    ValidationReport report;
    CHECK(Data::Decode("", state, report) == Data::DecodeResult::Empty);
    CHECK(Data::Decode("{ not json", state, report) == Data::DecodeResult::BadJson);
    CHECK(Data::Decode(R"({"schema":99})", state, report) == Data::DecodeResult::TooNew);
    CHECK(Data::Decode(R"({"schema":0})", state, report) == Data::DecodeResult::Invalid);
    CHECK(report.Has("C01"));
    CHECK(report.Has("C02"));
    CHECK(report.Has("C05"));
}

TEST_CASE("Codec tolerates unknown enum values and repairs order numbering", "[codec]")
{
    const std::string text = R"({"schema":1,"nextOrder":1,
        "members":[{"id":"sofia","status":"retired"}],
        "orders":[{"n":7,"date":[1,201,0,1],"kind":"founding","args":[["preset","default"]],"status":"inForce"}]})";
    WarbandState     state;
    ValidationReport report;
    REQUIRE(Data::Decode(text, state, report) == Data::DecodeResult::Ok);
    CHECK(report.Has("C04"));
    CHECK(state.members[0].status == MemberStatus::Active);
    CHECK(state.nextOrder == 8);
    CHECK(state.orders[0].args[0].second == "default");
}
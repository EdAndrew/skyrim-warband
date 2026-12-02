#include <catch2/catch_test_macros.hpp>

#include "Helpers.h"
#include "domain/Commands.h"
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

TEST_CASE("Initial state copies the preset and its structure under order No. 1", "[state]")
{
    const auto preset = DefaultPreset();
    const auto state = InitialState(preset, kDay1, "default", "0.25.0");

    REQUIRE(state.orders.size() == 1);
    CHECK(state.orders[0].number == 1);
    CHECK(state.orders[0].kind == OrderKind::Founding);
    CHECK(state.nextOrder == 2);
    CHECK(state.members.size() == 1);   // public default: the Commander only
    CHECK(state.assignments.size() == 1);
    CHECK(state.grants.size() == 1);
    CHECK(state.FindMember("commander")->joined.has_value());
    CHECK(state.units == preset.units);
    CHECK(state.posts == preset.posts);
}

TEST_CASE("Composed roster equals the preset before any change", "[state]")
{
    const auto       preset = DefaultPreset();
    const auto       state = InitialState(preset, kDay1, "default", "0.25.0");
    ValidationReport report;
    const auto       roster = Compose(preset, state, report);
    CHECK(report.Count(Severity::Error) == 0);
    CHECK(roster.members.size() == 1);
    RankSystem ranks(roster);
    PostSystem posts(roster);
    CHECK(ranks.RankOf("commander")->code == "R9");
    CHECK(posts.ChiefOf("hq")->id == "commander");
    CHECK(posts.OwnCountOf("squad4").filled == 0);
    CHECK(posts.OwnCountOf("squad4").total == 3);
}

TEST_CASE("Compose uses the structure of the save, the preset's only when the save has none", "[state]")
{
    const auto preset = DefaultPreset();
    auto       state = InitialState(preset, kDay1, "default", "0.25.0");
    std::ranges::find(state.posts, "detachment.attache", &Post::id)->name = "Attaché to Jorrvaskr";
    std::erase_if(state.units, [](const Unit& u) { return u.id == "squad6"; });
    std::erase_if(state.posts, [](const Post& p) { return p.unit == "squad6"; });

    ValidationReport report;
    auto             roster = Compose(preset, state, report);
    CHECK(report.Count(Severity::Error) == 0);
    CHECK(roster.FindPost("detachment.attache")->name == "Attaché to Jorrvaskr");
    CHECK(roster.FindUnit("squad6") == nullptr);
    CHECK(roster.FindPost("squad6.guard") == nullptr);

    state.units.clear();
    state.posts.clear();
    roster = Compose(preset, state, report);
    CHECK(roster.FindUnit("squad6") != nullptr);
    CHECK(roster.FindPost("detachment.attache")->name == "Attaché");
}

TEST_CASE("Compose: extra members, missing members, only active members hold posts", "[state]")
{
    const auto preset = DefaultPreset();
    auto       state = InitialState(preset, kDay1, "default", "0.25.0");
    Member     lucia;
    lucia.id = "lucia";
    lucia.name = "Lucia";
    lucia.forms.push_back({ "Skyrim.esm", 0x0001A6A5 });
    state.extraMembers.push_back(lucia);
    state.members.push_back({ "lucia", MemberStatus::Active, kDay1, std::nullopt });
    Member mjoll = lucia;
    mjoll.id = "mjoll";
    mjoll.status = MemberStatus::NotJoined;
    state.extraMembers.push_back(mjoll);   // not in state.members: counts as not joined
    state.assignments.push_back({ "lucia", "squad1.guard" });
    state.assignments.push_back({ "mjoll", "squad1.archer" });   // stale: not joined, no post

    ValidationReport report;
    const auto       roster = Compose(preset, state, report);
    CHECK(report.Count(Severity::Error) == 0);
    CHECK(roster.FindMember("lucia")->status == MemberStatus::Active);
    CHECK(roster.FindMember("mjoll")->status == MemberStatus::NotJoined);
    PostSystem posts(roster);
    CHECK(posts.PostOf("lucia")->post == "squad1.guard");
    CHECK(posts.PostOf("mjoll") == nullptr);
    CHECK(posts.HoldersOf("squad1.archer").empty());
}

TEST_CASE("New preset members can be merged under one order", "[state]")
{
    const auto preset = DefaultPreset();
    auto       state = InitialState(preset, kDay1, "default", "0.25.0");
    state.members.clear();
    state.assignments.clear();
    state.grants.clear();

    CHECK(NewPresetMembers(preset, state).size() == 1);
    CHECK(MergeNewMembers(state, preset, GameDate{ 20.0f, 201, 8, 1 }) == 1);
    CHECK(NewPresetMembers(preset, state).empty());
    CHECK(state.orders.back().kind == OrderKind::MergePreset);
    CHECK(MergeNewMembers(state, preset, kDay1) == 0);
}

TEST_CASE("Codec round-trips the whole state", "[codec]")
{
    const auto preset = DefaultPreset();
    auto       state = InitialState(preset, kDay1, "default", "0.25.0");
    REQUIRE(Execute(state, preset, ImportPlanCmd{ Tests::Prussia() }, kDay1).Ok());
    REQUIRE(Execute(state, preset, EnlistCmd{ "serana" }, kDay1).Ok());
    Member extra;
    extra.id = "lucia";
    extra.name = "Lucia";
    extra.nameZh = "露西亚";
    extra.bioZh = "测试";
    extra.notes = "A note.";
    extra.plannedPost = "squad5.guard";
    extra.nexusId = 12345;
    extra.forms.push_back({ "Skyrim.esm", 0x0001A6A5 });
    state.extraMembers.push_back(extra);
    state.members.push_back({ "lucia", MemberStatus::Left, kDay1, GameDate{ 30.0f, 201, 9, 2 } });
    state.IssueOrder(kDay1, OrderKind::Discharge, { { "member", "lucia" } });
    state.rankHistory.push_back({ 2, kDay1, "auri", "R4", "R5", ChangeKind::Promoted });
    REQUIRE(std::ranges::find(state.posts, "detachment.attache", &Post::id)->nameZh == "驻月瓦斯卡武官");

    const auto       text = Data::Encode(state);
    WarbandState     back;
    ValidationReport report;
    REQUIRE(Data::Decode(text, back, report) == Data::DecodeResult::Ok);
    CHECK(report.issues.empty());
    CHECK(back == state);
    CHECK(Data::Encode(back) == text);
}

TEST_CASE("Schema 1 saves migrate: concurrent posts dropped, then schema 3 without a structure", "[codec]")
{
    const std::string v1 = R"({"schema":1,"nextOrder":3,"preset":{"id":"default","version":"0.1.0"},
        "members":[{"id":"sofia","status":"active"}],
        "assignments":[{"member":"sofia","post":"intel.head","mode":"formal","primary":true,"sinceDays":10},
                       {"member":"sofia","post":"logistics.chestKeeper","mode":"concurrent","primary":false,"sinceDays":10},
                       {"member":"lydia","post":"squad2.leader","mode":"formal","sinceDays":10}],
        "grants":[{"member":"altair","rank":"R9","type":"honorary","sinceDays":10}],
        "orders":[{"n":1,"date":[10,201,7,1],"kind":"founding","args":[],"status":"inForce"},
                  {"n":2,"date":[11,201,7,2],"kind":"setMode","args":[["member","sofia"]],"status":"inForce"}],
        "postHistory":[{"order":1,"date":[10,201,7,1],"member":"sofia","post":"intel.head","mode":"acting","change":"initial"}],
        "rankHistory":[{"order":1,"date":[10,201,7,1],"member":"altair","from":"","to":"R9","type":"honorary","change":"initial"}]})";
    WarbandState     state;
    ValidationReport report;
    REQUIRE(Data::Decode(v1, state, report) == Data::DecodeResult::Ok);
    CHECK(report.Has("C06"));
    CHECK(report.Has("C07"));
    CHECK(state.schemaVersion == WarbandState::kSchemaVersion);
    REQUIRE(state.assignments.size() == 1);   // lydia is not a member of this save: no post
    CHECK(state.assignments[0].post == "intel.head");
    CHECK(state.units.empty());               // no structure given: the preset's is used
    CHECK(state.grants[0].rank == "R6");
    CHECK(report.Has("C09"));
    CHECK(state.orders.size() == 3);          // + the Lore migration order
    CHECK(state.orders[1].kind == OrderKind::SetMode);
    CHECK(state.orders.back().kind == OrderKind::LoreMigration);
    CHECK(state.nextOrder == 4);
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
    const std::string text = R"({"schema":3,"nextOrder":1,
        "members":[{"id":"sofia","status":"retired"},{"id":"serana","status":"designate"}],
        "orders":[{"n":7,"date":[1,201,0,1],"kind":"founding","args":[["preset","default"]],"status":"inForce"}]})";
    WarbandState     state;
    ValidationReport report;
    REQUIRE(Data::Decode(text, state, report) == Data::DecodeResult::Ok);
    CHECK(report.Has("C04"));
    CHECK(state.members[0].status == MemberStatus::Active);
    CHECK(state.members[1].status == MemberStatus::NotJoined);   // v0.2 status read as not joined
    CHECK(state.nextOrder == 9);   // + the Lore migration order
    CHECK(state.orders[0].args[0].second == "default");
}

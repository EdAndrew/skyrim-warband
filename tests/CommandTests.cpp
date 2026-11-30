#include <catch2/catch_test_macros.hpp>

#include "Helpers.h"
#include "domain/Commands.h"
#include "domain/PostSystem.h"
#include "domain/RankSystem.h"

using namespace SW;
using namespace SW::Domain;

namespace
{
    const GameDate kDay{ 100.0f, 201, 7, 17 };

    struct World
    {
        Roster       preset;
        WarbandState state;

        World()
        {
            ValidationReport report;
            preset = Data::LoadPreset(Tests::DataDir(), "default", report);
            REQUIRE(report.Count(Severity::Error) == 0);
            state = InitialState(preset, GameDate{ 10.0f, 201, 7, 1 }, "default", "0.2.0");
        }

        CommandResult Run(const Command& a_cmd) { return Execute(state, preset, a_cmd, kDay); }

        Roster View()
        {
            ValidationReport report;
            return Compose(preset, state, report);
        }

        std::string PostOf(std::string_view m) const
        {
            const auto it = std::ranges::find(state.assignments, m, &Assignment::member);
            return it == state.assignments.end() ? std::string{} : it->post;
        }

        std::string RankOf(std::string_view m) const
        {
            const auto it = std::ranges::find(state.grants, m, &RankGrant::member);
            return it == state.grants.end() ? std::string{} : it->rank;
        }
    };
}

TEST_CASE("Assign to a post held by a designate: transfer, order No. 2", "[commands]")
{
    World      w;
    const auto r = w.Run(AssignCmd{ "ashe", "squad2.melee" });
    REQUIRE(r.Ok());
    CHECK(r.orderNumber == 2);
    CHECK(r.kind == OrderKind::Transfer);
    CHECK(w.PostOf("ashe") == "squad2.melee");
    CHECK(w.PostOf("reverie").empty());
    CHECK(r.Has("cmd.info.displaces"));
    CHECK(w.RankOf("ashe") == "R9");

    const auto view = w.View();
    PostSystem posts(view);
    CHECK(posts.GradeOf("ashe") == PostGrade::Soldier);
    CHECK(posts.HoldersOf("squad1.leader").empty());
}

TEST_CASE("Assign to an occupied post moves the holder to unassigned", "[commands]")
{
    World      w;
    const auto r = w.Run(AssignCmd{ "yuki", "intel.head" });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.info.displaces"));
    CHECK(w.PostOf("yuki") == "intel.head");
    CHECK(w.PostOf("sofia").empty());
}

TEST_CASE("Assign: errors and the Commander's seat", "[commands]")
{
    World w;
    CHECK(w.Run(AssignCmd{ "nobody", "intel.head" }).Has("cmd.err.unknownMember"));
    CHECK(w.Run(AssignCmd{ "sofia", "nowhere" }).Has("cmd.err.unknownPost"));
    CHECK(w.Run(AssignCmd{ "sofia", "intel.head" }).Has("cmd.err.alreadyHolds"));
    CHECK(w.Run(AssignCmd{ "sofia", "hq.commander" }).Has("cmd.err.commanderSeat"));
    CHECK(w.state.orders.size() == 1);
}

TEST_CASE("Assigning a member who has not joined is allowed (not arrived)", "[commands]")
{
    World      w;
    const auto r = w.Run(AssignCmd{ "valerica", "admin.president" });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.info.notArrived"));
    const auto view = w.View();
    PostSystem posts(view);
    CHECK_FALSE(posts.InPost(*posts.PostOf("valerica")));
}

TEST_CASE("Unassign leaves the member unassigned", "[commands]")
{
    World w;
    REQUIRE(w.Run(UnassignCmd{ "auri" }).Ok());
    CHECK(w.PostOf("auri").empty());
    CHECK(w.Run(UnassignCmd{ "auri" }).Has("cmd.err.noPost"));
    CHECK(w.Run(UnassignCmd{ "commander" }).Has("cmd.err.commander"));
}

TEST_CASE("Set rank: any rank up or down, remove, R13 reserved", "[commands]")
{
    World w;
    auto  up = w.Run(SetRankCmd{ "auri", "R10" });
    REQUIRE(up.Ok());
    CHECK(up.kind == OrderKind::Promote);
    auto down = w.Run(SetRankCmd{ "auri", "R2" });
    REQUIRE(down.Ok());
    CHECK(down.kind == OrderKind::Demote);
    CHECK(w.RankOf("auri") == "R2");
    CHECK(w.Run(SetRankCmd{ "auri", "R2" }).Has("cmd.err.sameRank"));
    CHECK(w.Run(SetRankCmd{ "auri", "R13" }).Has("cmd.err.supremeOnly"));
    CHECK(w.Run(SetRankCmd{ "auri", "R99" }).Has("cmd.err.unknownRank"));
    auto first = w.Run(SetRankCmd{ "toccata", "R1" });
    REQUIRE(first.Ok());
    CHECK(first.kind == OrderKind::GrantRank);
    auto revoke = w.Run(SetRankCmd{ "toccata", "" });
    REQUIRE(revoke.Ok());
    CHECK(revoke.kind == OrderKind::RevokeRank);
    CHECK(w.RankOf("toccata").empty());
    CHECK(w.state.rankHistory.back().change == ChangeKind::Revoked);
}

TEST_CASE("Enlist: designated member takes up her post", "[commands]")
{
    World      w;
    const auto r = w.Run(EnlistCmd{ "serana" });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.info.takesUpPost"));
    CHECK(w.state.FindMember("serana")->status == MemberStatus::Active);
    const auto view = w.View();
    PostSystem posts(view);
    CHECK(posts.InPost(*posts.PostOf("serana")));
    CHECK(w.Run(EnlistCmd{ "serana" }).Has("cmd.err.alreadyActive"));
}

TEST_CASE("Enlist a new member from outside the preset", "[commands]")
{
    World  w;
    Member lucia;
    lucia.id = "lucia";
    lucia.name = "Lucia";
    lucia.forms.push_back({ "Skyrim.esm", 0x0001A6A5 });
    const auto preview = Check(w.state, w.preset, EnlistCmd{ "", lucia }, kDay);
    CHECK(std::ranges::find(preview.args, std::pair<std::string, std::string>{ "name", "Lucia" }) != preview.args.end());
    REQUIRE(w.Run(EnlistCmd{ "", lucia }).Ok());
    CHECK(w.Run(AssignCmd{ "lucia", "squad3.healer" }).Ok());
    CHECK(w.Run(SetRankCmd{ "lucia", "R1" }).Ok());
    lucia.id = "sofia";
    CHECK(w.Run(EnlistCmd{ "", lucia }).Has("cmd.err.idTaken"));
}

TEST_CASE("Discharge vacates the post, keeps the rank; rejoin possible", "[commands]")
{
    World w;
    REQUIRE(w.Run(DischargeCmd{ "onean" }).Ok());
    CHECK(w.state.FindMember("onean")->status == MemberStatus::Left);
    CHECK(w.PostOf("onean").empty());
    CHECK_FALSE(w.RankOf("onean").empty());
    CHECK(w.Run(DischargeCmd{ "commander" }).Has("cmd.err.commander"));
    CHECK(w.Run(AssignCmd{ "onean", "regiment.surgeon" }).Has("cmd.err.memberLeft"));
    CHECK(w.Run(EnlistCmd{ "onean" }).Ok());
}

TEST_CASE("Check previews without changing the state", "[commands]")
{
    World      w;
    const auto before = w.state;
    const auto r = Check(w.state, w.preset, AssignCmd{ "ashe", "squad3.melee" }, kDay);
    CHECK(r.Ok());
    CHECK(r.orderNumber == 2);
    CHECK(w.state == before);
}

TEST_CASE("Commands survive a co-save round trip", "[commands]")
{
    World w;
    REQUIRE(w.Run(AssignCmd{ "ashe", "squad3.melee" }).Ok());
    REQUIRE(w.Run(SetRankCmd{ "auri", "R5" }).Ok());
    WarbandState     back;
    ValidationReport report;
    REQUIRE(Data::Decode(Data::Encode(w.state), back, report) == Data::DecodeResult::Ok);
    CHECK(back == w.state);
    CHECK(back.nextOrder == 4);
}
#include <catch2/catch_test_macros.hpp>

#include "Helpers.h"
#include "domain/Commands.h"
#include "domain/Names.h"
#include "domain/PostSystem.h"
#include "domain/RankSystem.h"

using namespace SW;
using namespace SW::Domain;

namespace
{
    const GameDate kDay{ 100.0f, 201, 7, 17 };

    // Public default preset (the Captain only) + the Prussia plan imported (Order No. 2): 25 planned members.
    struct World
    {
        Roster       preset;
        WarbandState state;

        explicit World(bool a_prussia = true)
        {
            ValidationReport report;
            preset = Data::LoadPreset(Tests::DataDir(), "default", report);
            REQUIRE(report.Count(Severity::Error) == 0);
            state = InitialState(preset, GameDate{ 10.0f, 201, 7, 1 }, "default", "0.25.0");
            if (a_prussia) {
                REQUIRE(Run(ImportPlanCmd{ Tests::Prussia() }).Ok());
            }
        }

        CommandResult Run(const Command& a_cmd) { return Execute(state, preset, a_cmd, kDay); }

        void Enlist(std::initializer_list<const char*> a_ids)
        {
            for (const auto* id : a_ids) {
                REQUIRE(Run(EnlistCmd{ id }).Ok());
            }
        }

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

        const Member* Extra(std::string_view m) const
        {
            const auto it = std::ranges::find(state.extraMembers, m, &Member::id);
            return it == state.extraMembers.end() ? nullptr : &*it;
        }
    };

    std::string Arg(const CommandResult& a_result, std::string_view a_key)
    {
        for (const auto& [k, v] : a_result.args) {
            if (k == a_key) return v;
        }
        return {};
    }
}

TEST_CASE("Import the Prussia plan: one order, planned members not joined, no posts held", "[commands][plan]")
{
    World      w(false);
    const auto r = w.Run(ImportPlanCmd{ Tests::Prussia() });
    REQUIRE(r.Ok());
    CHECK(r.orderNumber == 2);
    CHECK(r.kind == OrderKind::ImportPlan);
    CHECK(Arg(r, "plan") == "The Prussia");
    CHECK(Arg(r, "planZh") == "天际普鲁士");
    CHECK(Arg(r, "structure") == "1");
    CHECK(Arg(r, "members") == "24");
    CHECK(Arg(r, "unassigned").empty());
    CHECK(w.state.orders.size() == 2);
    CHECK(w.state.extraMembers.size() == 24);
    CHECK(w.state.assignments.size() == 1);   // the Captain's post only
    CHECK(w.state.FindMember("serana")->status == MemberStatus::NotJoined);
    CHECK(w.Extra("serana")->plannedPost == "staff.chief");
    CHECK(w.Extra("serana")->nameZh == "瑟拉娜");
    CHECK(w.Extra("valerica")->plannedPost == "admin.president");
    CHECK(w.RankOf("serana") == "R8");
    CHECK(w.RankOf("ashe") == "R6");
    CHECK(w.RankOf("jordis").empty());

    // the renamed attaché post uses the generic line of its type (num 0)
    const auto* attache = &*std::ranges::find(w.state.posts, "detachment.attache", &Post::id);
    CHECK(attache->name == "Attaché to Jorrvaskr");
    CHECK(attache->nameZh == "驻月瓦斯卡武官");
    CHECK(attache->num == 0);
    CHECK(attache->type == "attache");

    const auto view = w.View();
    PostSystem posts(view);
    CHECK(posts.CountOf("hq").filled == 1);
    CHECK(posts.CountOf("hq").total == 29);
}

TEST_CASE("Importing a plan again updates members who have not joined, without duplicates", "[commands][plan]")
{
    World w;
    w.Enlist({ "sofia" });
    auto plan = Tests::Prussia();
    plan.members[0].member.plannedPost = "squad5.mage";   // Valerica
    const auto r = w.Run(ImportPlanCmd{ plan });
    REQUIRE(r.Ok());
    CHECK(Arg(r, "members") == "23");   // Sofia is in the warband: kept as she is
    CHECK(r.Has("cmd.info.planKeeps"));
    CHECK(w.state.extraMembers.size() == 24);
    CHECK(w.Extra("valerica")->plannedPost == "squad5.mage");
    CHECK(w.PostOf("sofia") == "intel.head");
}

TEST_CASE("Enlist: she takes up her planned post when it is vacant", "[commands]")
{
    World      w;
    const auto r = w.Run(EnlistCmd{ "serana" });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.info.takesUpPost"));
    CHECK(Arg(r, "post") == "staff.chief");
    CHECK(w.state.FindMember("serana")->status == MemberStatus::Active);
    CHECK(w.PostOf("serana") == "staff.chief");
    CHECK(w.Extra("serana")->plannedPost.empty());
    CHECK(w.state.postHistory.back().change == ChangeKind::Appointed);
    CHECK(w.Run(EnlistCmd{ "serana" }).Has("cmd.err.alreadyActive"));
}

TEST_CASE("Enlist: an occupied planned post leaves her unassigned", "[commands]")
{
    World w;
    w.Enlist({ "ashe" });
    REQUIRE(w.Run(AssignCmd{ "ashe", "squad1.guard" }).Ok());
    const auto r = w.Run(EnlistCmd{ "jordis" });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.info.plannedPostTaken"));
    CHECK(Arg(r, "post").empty());
    CHECK(w.PostOf("jordis").empty());
    CHECK(w.state.FindMember("jordis")->status == MemberStatus::Active);
}

TEST_CASE("Only members in the warband hold posts", "[commands]")
{
    World w;
    CHECK(w.Run(AssignCmd{ "valerica", "admin.president" }).Has("cmd.err.notJoined"));
    w.Enlist({ "valerica" });
    CHECK(w.PostOf("valerica") == "admin.president");
}

TEST_CASE("Assign to an occupied post moves the holder to unassigned", "[commands]")
{
    World w;
    w.Enlist({ "sofia", "yuki" });
    const auto r = w.Run(AssignCmd{ "yuki", "intel.head" });
    REQUIRE(r.Ok());
    CHECK(r.kind == OrderKind::Transfer);
    CHECK(r.Has("cmd.info.displaces"));
    CHECK(w.PostOf("yuki") == "intel.head");
    CHECK(w.PostOf("sofia").empty());
    CHECK(w.RankOf("yuki") == "R1");
}

TEST_CASE("Assign: errors and the Captain's seat", "[commands]")
{
    World w;
    w.Enlist({ "sofia" });
    const auto orders = w.state.orders.size();
    CHECK(w.Run(AssignCmd{ "nobody", "intel.head" }).Has("cmd.err.unknownMember"));
    CHECK(w.Run(AssignCmd{ "sofia", "nowhere" }).Has("cmd.err.unknownPost"));
    CHECK(w.Run(AssignCmd{ "sofia", "intel.head" }).Has("cmd.err.alreadyHolds"));
    CHECK(w.Run(AssignCmd{ "sofia", "hq.commander" }).Has("cmd.err.commanderSeat"));
    CHECK(w.state.orders.size() == orders);
}

TEST_CASE("Unassign leaves the member unassigned", "[commands]")
{
    World w;
    w.Enlist({ "auri" });
    REQUIRE(w.Run(UnassignCmd{ "auri" }).Ok());
    CHECK(w.PostOf("auri").empty());
    CHECK(w.Run(UnassignCmd{ "auri" }).Has("cmd.err.noPost"));
    CHECK(w.Run(UnassignCmd{ "commander" }).Has("cmd.err.commander"));
}

TEST_CASE("Set rank: any rank up or down, remove, R9 reserved", "[commands]")
{
    World w;
    auto  up = w.Run(SetRankCmd{ "auri", "R7" });
    REQUIRE(up.Ok());
    CHECK(up.kind == OrderKind::Promote);
    auto down = w.Run(SetRankCmd{ "auri", "R1" });
    REQUIRE(down.Ok());
    CHECK(down.kind == OrderKind::Demote);
    CHECK(w.RankOf("auri") == "R1");
    CHECK(w.Run(SetRankCmd{ "auri", "R1" }).Has("cmd.err.sameRank"));
    CHECK(w.Run(SetRankCmd{ "auri", "R9" }).Has("cmd.err.supremeOnly"));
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

TEST_CASE("Enlist a new member from outside the plan", "[commands]")
{
    World  w;
    Member lucia;
    lucia.id = "lucia";
    lucia.name = "Lucia";
    lucia.forms.push_back({ "Skyrim.esm", 0x0001A6A5 });
    const auto preview = Check(w.state, w.preset, EnlistCmd{ "", lucia }, kDay);
    CHECK(Arg(preview, "name") == "Lucia");
    REQUIRE(w.Run(EnlistCmd{ "", lucia }).Ok());
    CHECK(w.PostOf("lucia").empty());
    CHECK(w.Run(AssignCmd{ "lucia", "squad5.guard" }).Ok());
    CHECK(w.Run(SetRankCmd{ "lucia", "R1" }).Ok());
    lucia.id = "sofia";
    CHECK(w.Run(EnlistCmd{ "", lucia }).Has("cmd.err.idTaken"));
}

TEST_CASE("Discharge vacates the post, keeps the rank; rejoin possible", "[commands]")
{
    World w;
    w.Enlist({ "onean" });
    REQUIRE(w.PostOf("onean") == "infirmary.chief");
    REQUIRE(w.Run(DischargeCmd{ "onean" }).Ok());
    CHECK(w.state.FindMember("onean")->status == MemberStatus::Left);
    CHECK(w.PostOf("onean").empty());
    CHECK_FALSE(w.RankOf("onean").empty());
    CHECK(w.Run(DischargeCmd{ "commander" }).Has("cmd.err.commander"));
    CHECK(w.Run(AssignCmd{ "onean", "infirmary.chief" }).Has("cmd.err.memberLeft"));
    CHECK(w.Run(EnlistCmd{ "onean" }).Ok());
    CHECK(w.PostOf("onean").empty());   // the plan was fulfilled once; she rejoins unassigned
}

TEST_CASE("Plan import: removed posts unassign members, planned posts follow the structure", "[commands][plan]")
{
    World w;
    w.Enlist({ "jordis", "auri" });
    REQUIRE(w.PostOf("jordis") == "squad1.guard");
    Plan cut;
    cut.id = "cut";
    cut.name = "Cut";
    cut.hasStructure = true;
    cut.baseGeneric = true;
    cut.removeUnits = { "regiment" };   // with squads 1-3
    PlanPost added;
    added.id = "regiment2.herald";
    added.unit = "regiment2";
    added.name = "Herald";
    added.type = "envoy";
    cut.posts.push_back(added);
    const auto r = w.Run(ImportPlanCmd{ cut });
    REQUIRE(r.Ok());
    CHECK(Arg(r, "unassigned") == "jordis,auri");
    CHECK(Arg(r, "structure") == "2");
    CHECK(w.PostOf("jordis").empty());
    CHECK(w.PostOf("auri").empty());
    CHECK(w.Extra("neisa")->plannedPost.empty());        // squad3 removed
    CHECK(w.Extra("reverie")->plannedPost == "squad4.guard");
    const auto view = w.View();
    CHECK(view.FindUnit("squad1") == nullptr);
    CHECK(view.FindPost("regiment.commander") == nullptr);
    REQUIRE(view.FindPost("regiment2.herald"));
    CHECK(view.FindPost("regiment2.herald")->num == 0);
    CHECK(Names::PostTypeCode(view.FindPost("regiment2.herald")->type) == 118);
    w.Enlist({ "lydia" });   // planned squad2.guard was removed: unassigned
    CHECK(w.PostOf("lydia").empty());
}

TEST_CASE("Plan import warns about unknown posts, ranks and NPCs already on the roster", "[commands][plan]")
{
    World  w;
    Member copy;
    copy.id = "seranaClone";
    copy.name = "Serana (copy)";
    copy.forms.push_back({ "Dawnguard.esm", 0x002B6C });
    REQUIRE(w.Run(EnlistCmd{ "", copy }).Ok());

    Plan plan;
    plan.id = "small";
    plan.hasStaffing = true;
    PlanMember a;
    a.member.id = "harkon";
    a.member.name = "Harkon";
    a.member.forms.push_back({ "Dawnguard.esm", 0x002B6C });   // Serana's NPC
    PlanMember b;
    b.member.id = "inigo";
    b.member.name = "Inigo";
    b.member.plannedPost = "nowhere";
    b.rank = "R9";
    plan.members = { a, b };
    const auto r = w.Run(ImportPlanCmd{ plan });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.warn.planFormTaken"));
    CHECK(r.Has("cmd.warn.planUnknownPlannedPost"));
    CHECK(r.Has("cmd.warn.planUnknownRank"));
    CHECK(Arg(r, "members") == "1");
    CHECK(w.Extra("harkon") == nullptr);
    REQUIRE(w.Extra("inigo"));
    CHECK(w.Extra("inigo")->plannedPost.empty());
    CHECK(w.RankOf("inigo").empty());
    CHECK(w.Run(ImportPlanCmd{ Plan{} }).Has("cmd.err.planEmpty"));
}

TEST_CASE("Check previews without changing the state", "[commands]")
{
    World w;
    w.Enlist({ "ashe" });
    const auto before = w.state;
    const auto r = Check(w.state, w.preset, AssignCmd{ "ashe", "squad3.guard" }, kDay);
    CHECK(r.Ok());
    CHECK(r.orderNumber == before.nextOrder);
    CHECK(w.state == before);
    CHECK(Check(w.state, w.preset, ImportPlanCmd{ Tests::Prussia() }, kDay).Ok());
    CHECK(w.state == before);
}

TEST_CASE("Commands survive a co-save round trip", "[commands]")
{
    World w;
    w.Enlist({ "ashe" });
    REQUIRE(w.Run(AssignCmd{ "ashe", "squad3.guard" }).Ok());
    REQUIRE(w.Run(SetRankCmd{ "auri", "R5" }).Ok());
    WarbandState     back;
    ValidationReport report;
    REQUIRE(Data::Decode(Data::Encode(w.state), back, report) == Data::DecodeResult::Ok);
    CHECK(back == w.state);
    CHECK(back.nextOrder == 6);
}
TEST_CASE("Enlistment records where it came from", "[commands]")
{
    World w;
    const auto invited = w.Run(EnlistCmd{ "serana", std::nullopt, "dialogue" });
    REQUIRE(invited.Ok());
    CHECK(Arg(invited, "source") == "dialogue");

    const auto cheat = w.Run(EnlistCmd{ "ashe", std::nullopt, "advanced" });
    REQUIRE(cheat.Ok());
    CHECK(Arg(cheat, "source") == "advanced");

    const auto plain = w.Run(EnlistCmd{ "sofia" });   // no source: the order carries no extra argument
    REQUIRE(plain.Ok());
    CHECK(Arg(plain, "source").empty());
}

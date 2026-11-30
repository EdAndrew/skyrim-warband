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
        Roster         preset;
        PromotionRules rules;
        WarbandState   state;

        World()
        {
            ValidationReport report;
            preset = Data::LoadPreset(Tests::DataDir(), "default", report);
            rules = Data::LoadPromotionRules(Tests::DataDir(), report);
            REQUIRE(report.Count(Severity::Error) == 0);
            state = InitialState(preset, GameDate{ 10.0f, 201, 7, 1 }, "default", "0.1.0");
        }

        CommandResult Run(const Command& a_cmd, GameDate a_day = kDay) { return Execute(state, preset, rules, a_cmd, a_day); }

        Roster View()
        {
            ValidationReport report;
            return Compose(preset, state, report);
        }
    };

    const Assignment* Find(const WarbandState& s, std::string_view m, std::string_view p)
    {
        const auto it = std::ranges::find_if(s.assignments, [&](const Assignment& a) { return a.member == m && a.post == p; });
        return it == s.assignments.end() ? nullptr : &*it;
    }
}

TEST_CASE("Rules load from rank/promotion.json", "[commands]")
{
    World w;
    CHECK(w.rules.minDaysInRank.at("R4") == 30);
    CHECK(w.rules.maxByCommand == "R12");
}

TEST_CASE("SetMode: Sofia acting -> formal director, order No. 2", "[commands][hr]")
{
    World      w;
    const auto r = w.Run(SetModeCmd{ "sofia", "intel.head", AssignmentMode::Formal });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.warn.underRanked"));  // R8 in an R9-R11 post: warned, not blocked
    CHECK(r.orderNumber == 2);
    CHECK(Find(w.state, "sofia", "intel.head")->mode == AssignmentMode::Formal);
    CHECK(w.state.postHistory.back().change == ChangeKind::ModeChanged);
    CHECK(w.state.orders.back().kind == OrderKind::SetMode);
}

TEST_CASE("Appoint into a primary post transfers the member", "[commands][hr]")
{
    World w;
    // Ashe from First Squad leader to Second Squad melee (Lydia keeps leading the Second Squad)
    const auto r = w.Run(AppointCmd{ "ashe", "squad2.melee", AssignmentMode::Formal });
    REQUIRE(r.Ok());
    CHECK(r.kind == OrderKind::Transfer);
    CHECK(r.Has("cmd.warn.overRanked"));  // major in a soldier post
    CHECK(Find(w.state, "ashe", "squad1.leader") == nullptr);
    CHECK(Find(w.state, "ashe", "squad2.melee")->primary);
    const auto& h = w.state.postHistory;
    REQUIRE(h.size() >= 2);
    CHECK(h[h.size() - 2].change == ChangeKind::Dismissed);
    CHECK(h.back().change == ChangeKind::Transferred);

    const auto view = w.View();
    RankSystem ranks(view);
    PostSystem posts(view, ranks);
    CHECK(posts.GradeOf("ashe") == PostGrade::Soldier);
    CHECK(ranks.RankOf("ashe")->code == "R9");  // rank untouched by a personnel command
}

TEST_CASE("Appoint validation errors", "[commands][hr]")
{
    World w;
    CHECK(w.Run(AppointCmd{ "nobody", "intel.head" }).Has("cmd.err.unknownMember"));
    CHECK(w.Run(AppointCmd{ "sofia", "nowhere" }).Has("cmd.err.unknownPost"));
    CHECK(w.Run(AppointCmd{ "yuki", "intel.head" }).Has("cmd.err.postFull"));
    CHECK(w.Run(AppointCmd{ "sofia", "intel.head", AssignmentMode::Acting }).Has("cmd.err.alreadyHolds"));
    CHECK(w.Run(AppointCmd{ "valerica", "squad3.ranged" }).Has("cmd.err.notActive"));  // designate member cannot be appointed in post
    CHECK(w.Run(AppointCmd{ "valerica", "squad3.ranged", AssignmentMode::Designate }).Ok());
    CHECK(w.state.orders.size() == 2);  // only the successful one issued an order
}

TEST_CASE("Concurrent post on a full post is only a warning", "[commands][hr]")
{
    World      w;
    const auto r = w.Run(AppointCmd{ "lydia", "intel.scout", AssignmentMode::Concurrent });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.warn.postFull"));
    CHECK_FALSE(Find(w.state, "lydia", "intel.scout")->primary);
    CHECK(Find(w.state, "lydia", "squad2.leader")->primary);  // primary untouched
}

TEST_CASE("Dismiss the only post leaves the member unassigned", "[commands][hr]")
{
    World      w;
    const auto r = w.Run(DismissCmd{ "auri", "squad1.ranged" });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.info.becomesUnassigned"));
    const auto view = w.View();
    RankSystem ranks(view);
    PostSystem posts(view, ranks);
    CHECK(posts.GradeOf("auri") == PostGrade::Unassigned);
    CHECK(w.Run(DismissCmd{ "auri", "squad1.ranged" }).Has("cmd.err.notHolding"));
}

TEST_CASE("SetMode rules for primary and secondary posts", "[commands][hr]")
{
    World w;
    CHECK(w.Run(SetModeCmd{ "sofia", "intel.head", AssignmentMode::Concurrent }).Has("cmd.err.primaryNotConcurrent"));
    CHECK(w.Run(SetModeCmd{ "sofia", "logistics.chestKeeper", AssignmentMode::Formal }).Has("cmd.err.secondaryMustBeConcurrent"));
    CHECK(w.Run(SetModeCmd{ "sofia", "intel.head", AssignmentMode::Acting }).Has("cmd.err.sameMode"));
}

TEST_CASE("Enlist a designated member confirms her designated posts", "[commands][hr]")
{
    World      w;
    const auto r = w.Run(EnlistCmd{ "serana" });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.info.designatedConfirmed"));
    CHECK(w.state.FindMember("serana")->status == MemberStatus::Active);
    CHECK(Find(w.state, "serana", "staff.chief")->mode == AssignmentMode::Formal);
    CHECK(w.Run(EnlistCmd{ "serana" }).Has("cmd.err.alreadyActive"));
}

TEST_CASE("Enlist a new member from outside the preset", "[commands][hr]")
{
    World  w;
    Member lucia;
    lucia.id = "lucia";
    lucia.name = "Lucia";
    lucia.forms.push_back({ "Skyrim.esm", 0x0001A6A5 });
    REQUIRE(w.Run(EnlistCmd{ "", lucia }).Ok());
    CHECK(w.state.extraMembers.size() == 1);
    CHECK(w.Run(AppointCmd{ "lucia", "squad3.healer" }).Ok());
    CHECK(w.Run(GrantRankCmd{ "lucia", "R1" }).Ok());
    lucia.id = "sofia";
    CHECK(w.Run(EnlistCmd{ "", lucia }).Has("cmd.err.idTaken"));
}

TEST_CASE("Discharge vacates posts, keeps rank and history", "[commands][hr]")
{
    World      w;
    const auto r = w.Run(DischargeCmd{ "onean" });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.info.postsVacated"));
    CHECK(w.state.FindMember("onean")->status == MemberStatus::Left);
    CHECK(std::ranges::none_of(w.state.assignments, [](const Assignment& a) { return a.member == "onean"; }));
    CHECK(std::ranges::any_of(w.state.grants, [](const RankGrant& g) { return g.member == "onean"; }));
    CHECK(w.Run(DischargeCmd{ "commander" }).Has("cmd.err.commander"));
    CHECK(w.Run(AppointCmd{ "onean", "regiment.surgeon" }).Has("cmd.err.memberLeft"));
    CHECK(w.Run(EnlistCmd{ "onean" }).Ok());  // can rejoin
}

TEST_CASE("Grant rank: first grant, change, limits", "[commands][rnk]")
{
    World w;
    CHECK(w.Run(GrantRankCmd{ "toccata", "R1" }).Ok());
    CHECK(w.state.rankHistory.back().from.empty());
    CHECK(w.Run(GrantRankCmd{ "toccata", "R1" }).Has("cmd.err.sameRank"));
    CHECK(w.Run(GrantRankCmd{ "toccata", "R13" }).Has("cmd.err.aboveMax"));
    CHECK(w.Run(GrantRankCmd{ "toccata", "R99" }).Has("cmd.err.unknownRank"));
    const auto r = w.Run(GrantRankCmd{ "altair", "R10", RankType::Honorary });
    REQUIRE(r.Ok());
    CHECK(w.state.rankHistory.back().from == "R9");
    // a regular rank cannot be changed by granting: promotion rules apply
    CHECK(w.Run(GrantRankCmd{ "auri", "R6" }).Has("cmd.err.hasRankUsePromote"));
    CHECK(w.Run(GrantRankCmd{ "auri", "R1" }).Has("cmd.err.hasRankUsePromote"));
    CHECK(w.Run(GrantRankCmd{ "toccata", "R2", RankType::Honorary }).Has("cmd.err.hasRankUsePromote"));  // regular stays regular
    CHECK(w.Run(GrantRankCmd{ "brelyna", "R2", RankType::Honorary }).Ok());   // unranked: honorary first ...
    CHECK(w.Run(GrantRankCmd{ "brelyna", "R1" }).Ok());                        // ... then a regular rank is still possible
}

TEST_CASE("Skipping ranks by promotion needs special approval", "[commands][rnk]")
{
    World w;
    CHECK(w.Run(PromoteCmd{ "auri", "R6" }, GameDate{ 500.0f, 202, 0, 1 }).Has("cmd.err.skipNeedsSpecial"));
    CHECK(w.Run(PromoteCmd{ "auri", "R6", true }).Ok());
}

TEST_CASE("Promotion needs time in rank unless specially approved", "[commands][rnk]")
{
    World w;  // grants since day 10; Auri R4 needs 30 days
    auto  early = w.Run(PromoteCmd{ "auri", "R5" }, GameDate{ 20.0f, 201, 7, 11 });
    CHECK(early.Has("cmd.err.notEligible"));
    CHECK(w.Run(PromoteCmd{ "auri", "R5" }, GameDate{ 40.0f, 201, 8, 1 }).Ok());
    CHECK(w.state.rankHistory.back().change == ChangeKind::Promoted);
    CHECK(w.Run(PromoteCmd{ "auri", "R7" }, GameDate{ 200.0f, 202, 0, 1 }).Has("cmd.err.skipNeedsSpecial"));
    CHECK(w.Run(PromoteCmd{ "auri", "R7", true }, GameDate{ 41.0f, 201, 8, 2 }).Ok());  // special approval skips both
    CHECK(w.Run(PromoteCmd{ "auri", "R6" }).Has("cmd.err.notHigher"));
}

TEST_CASE("Promotion limits: honorary, unranked, R13", "[commands][rnk]")
{
    World w;
    CHECK(w.Run(PromoteCmd{ "altair", "R10", true }).Has("cmd.err.honorary"));
    CHECK(w.Run(PromoteCmd{ "toccata", "R2", true }).Has("cmd.err.noRankYet"));
    CHECK(w.Run(PromoteCmd{ "recorder", "R13", true }).Has("cmd.err.aboveMax"));
}

TEST_CASE("Promotion above the post range suggests a transfer", "[commands][rnk]")
{
    World      w;  // Lydia R7 leads a squad (R7-R8)
    const auto r = w.Run(PromoteCmd{ "lydia", "R9", true });
    REQUIRE(r.Ok());
    CHECK(r.Has("cmd.warn.considerTransfer"));
}

TEST_CASE("Promotion list", "[commands][rnk]")
{
    World      w;
    const auto view = w.View();
    const auto auri = Promotion(view, w.rules, "auri", GameDate{ 45.0f, 201, 8, 6 });
    REQUIRE(auri);
    CHECK(auri->current == "R4");
    CHECK(auri->next == "R5");
    CHECK(auri->days == 35);
    CHECK(auri->eligible);
    CHECK_FALSE(Promotion(view, w.rules, "auri", GameDate{ 15.0f, 201, 7, 6 })->eligible);
    CHECK_FALSE(Promotion(view, w.rules, "altair", kDay));     // honorary
    CHECK_FALSE(Promotion(view, w.rules, "commander", kDay));  // supreme
    CHECK(Promotion(view, w.rules, "serana", kDay)->next.empty());  // already at R12
}

TEST_CASE("Squad template gaps", "[commands][hr]")
{
    World      w;
    const auto view = w.View();
    const auto gaps1 = SquadGaps(view, "squad1");
    REQUIRE(gaps1.size() == 1);
    CHECK(gaps1[0].role == Role::Mage);
    CHECK(gaps1[0].designate == "khione");
    CHECK(SquadGaps(view, "squad3").size() == 4);
    CHECK(SquadGaps(view, "intel").empty());  // not a squad
}

TEST_CASE("Commands survive a co-save round trip", "[commands]")
{
    World w;
    REQUIRE(w.Run(SetModeCmd{ "sofia", "intel.head", AssignmentMode::Formal }).Ok());
    REQUIRE(w.Run(PromoteCmd{ "auri", "R5", true }).Ok());
    WarbandState     back;
    ValidationReport report;
    REQUIRE(Data::Decode(Data::Encode(w.state), back, report) == Data::DecodeResult::Ok);
    CHECK(back == w.state);
    CHECK(back.nextOrder == 4);
}
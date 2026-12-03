#include <catch2/catch_test_macros.hpp>

#include <set>

#include "Helpers.h"
#include "domain/Commands.h"
#include "domain/PostSystem.h"
#include "domain/RankSystem.h"
#include "domain/State.h"

using namespace SW;
using namespace SW::Domain;

// Co-save schema 2 (v0.2) -> 3 (v0.25): docs/12 section 11.2.2.
namespace
{
    const GameDate kSaved{ 140.0f, 201, 8, 3 };

    struct Sample
    {
        WarbandState v2;   // a realistic v0.2 save: the old 26-member preset, two members enlisted in game, a few changes

        Sample()
        {
            v2.presetId = "default";
            v2.presetVersion = "0.2.0";
            const auto add = [&](const std::string& a_id, MemberStatus a_status, const std::string& a_post) {
                v2.members.push_back({ a_id, a_status, a_status == MemberStatus::Active ? std::optional(GameDate{ 10.0f, 201, 7, 1 }) : std::nullopt, std::nullopt });
                if (!a_post.empty()) {
                    v2.assignments.push_back({ a_id, a_post, {}, 10.0f });
                }
            };
            add("commander", MemberStatus::Active, "hq.commander");
            add("serana", MemberStatus::Designate, "staff.chief");
            add("recorder", MemberStatus::Active, "personnel.head");
            add("aniya", MemberStatus::Active, "chancery.secretary");
            add("sofia", MemberStatus::Active, "intel.head");
            add("ashe", MemberStatus::Active, "squad1.leader");
            add("lydia", MemberStatus::Active, "squad2.leader");
            add("neisa", MemberStatus::Active, "squad3.leader");
            add("aphrodelyn", MemberStatus::Active, "dragonguard.leader");
            add("onean", MemberStatus::Active, "regiment.surgeon");
            add("auri", MemberStatus::Active, "squad1.ranged");
            add("khione", MemberStatus::Recruiting, "squad1.mage");
            add("altair", MemberStatus::Active, "detachment.attache");
            add("yuki", MemberStatus::Active, "intel.scout");
            add("lenora", MemberStatus::Recruiting, "logistics.head");
            add("astara", MemberStatus::Recruiting, "logistics.clerk");
            add("nena", MemberStatus::Recruiting, "logistics.storekeeper");
            add("valerica", MemberStatus::Designate, "staff.seniorOfficer");
            add("remiel", MemberStatus::Designate, "logistics.armourer");
            add("reverie", MemberStatus::Designate, "squad2.melee");
            add("celyria", MemberStatus::Designate, "squad2.mage");
            add("victoria", MemberStatus::Designate, "squad2.ranged");
            add("jordis", MemberStatus::Designate, "squad3.melee");
            // secunda is missing: the save was made before she was added to the preset
            add("brelyna", MemberStatus::Active, "reserve.reservist");
            add("toccata", MemberStatus::Active, "reserve.reservist");

            // enlisted in game
            Member lucia;
            lucia.id = "lucia";
            lucia.name = "Lucia";
            lucia.forms.push_back({ "Skyrim.esm", 0x0001A6A5 });
            v2.extraMembers.push_back(lucia);
            add("lucia", MemberStatus::Active, "squad1.melee");   // the guard post goes to Ashe (squad leader)
            Member mjoll = lucia;
            mjoll.id = "mjoll";
            mjoll.name = "Mjoll";
            v2.extraMembers.push_back(mjoll);
            add("mjoll", MemberStatus::Active, "squad3.healer");  // healer posts are removed

            for (const auto& [m, r] : std::vector<std::pair<std::string, std::string>>{ { "commander", "R13" }, { "serana", "R12" }, { "ashe", "R9" }, { "yuki", "R2" } }) {
                v2.grants.push_back({ m, r, {}, 10.0f });
            }
            v2.IssueOrder({ 10.0f, 201, 7, 1 }, OrderKind::Founding, { { "preset", "default" }, { "members", "26" } });
            v2.IssueOrder({ 12.0f, 201, 7, 3 }, OrderKind::Enlist, { { "member", "lucia" }, { "name", "Lucia" } });
            v2.IssueOrder(kSaved, OrderKind::Appoint, { { "member", "mjoll" }, { "post", "squad3.healer" } });
        }

        // the co-save text as v0.2 wrote it: schema 2, no structure
        std::string Text() const
        {
            auto doc = nlohmann::json::parse(Data::Encode(v2));
            doc["schema"] = 2;
            doc.erase("units");
            doc.erase("posts");
            for (auto& m : doc["members"]) {
                if (m["status"] == "notJoined") m["status"] = "designate";
            }
            return doc.dump();
        }
    };

    Roster Preset()
    {
        ValidationReport report;
        return Data::LoadPreset(Tests::DataDir(), "default", report);
    }

    std::string PostOf(const WarbandState& a_state, std::string_view a_member)
    {
        const auto it = std::ranges::find(a_state.assignments, a_member, &Assignment::member);
        return it == a_state.assignments.end() ? std::string{} : it->post;
    }

    const Member* Extra(const WarbandState& a_state, std::string_view a_member)
    {
        const auto it = std::ranges::find(a_state.extraMembers, a_member, &Member::id);
        return it == a_state.extraMembers.end() ? nullptr : &*it;
    }
}

TEST_CASE("Legacy post ids map to the v0.25 structure", "[migration]")
{
    CHECK(Data::MapLegacyPost("squad2.leader") == "squad2.guard");
    CHECK(Data::MapLegacyPost("squad3.melee") == "squad3.guard");
    CHECK(Data::MapLegacyPost("squad1.ranged") == "squad1.archer");
    CHECK(Data::MapLegacyPost("squad1.mage") == "squad1.mage");
    CHECK(Data::MapLegacyPost("squad2.healer").empty());
    CHECK(Data::MapLegacyPost("regiment.surgeon") == "infirmary.chief");
    CHECK(Data::MapLegacyPost("dragonguard.leader") == "regiment2.commander");
    CHECK(Data::MapLegacyPost("intel.scout").empty());
    CHECK(Data::MapLegacyPost("staff.seniorOfficer").empty());
    CHECK(Data::MapLegacyPost("logistics.armourer").empty());
    CHECK(Data::MapLegacyPost("intel.head") == "intel.head");
}

TEST_CASE("Schema 2 save migrates to the generic structure and keeps everybody", "[migration][codec]")
{
    const auto       preset = Preset();
    const auto       legacy = Tests::LegacyMembers();
    REQUIRE(legacy.size() == 25);
    const Sample     sample;
    WarbandState     state;
    ValidationReport report;
    REQUIRE(Data::Decode(sample.Text(), state, report, { &preset, &legacy }) == Data::DecodeResult::Ok);
    CHECK(report.Has("C07"));
    CHECK_FALSE(report.Has("C08"));
    CHECK(state.schemaVersion == 4);
    CHECK(report.Has("C09"));
    CHECK(state.units == preset.units);
    CHECK(state.posts == preset.posts);

    // one order, dated like the last order (the game re-dates it on load)
    REQUIRE(state.orders.size() == 5);
    const auto& order = state.orders[3];   // structure migration; the last one is the Lore migration
    CHECK(order.kind == OrderKind::Restructure);
    CHECK(order.number == 4);
    CHECK(order.date == kSaved);
    CHECK(state.orders.back().kind == OrderKind::LoreMigration);
    CHECK(state.nextOrder == 6);
    std::set<std::string> unassigned;
    for (const auto& [k, v] : order.args) {
        if (k != "unassigned") continue;
        for (std::size_t start = 0;;) {
            const auto end = v.find(',', start);
            unassigned.insert(v.substr(start, end - start));
            if (end == std::string::npos) break;
            start = end + 1;
        }
    }
    CHECK(unassigned == std::set<std::string>{ "yuki", "lucia", "mjoll" });

    // members in the warband: mapped posts
    CHECK(PostOf(state, "commander") == "hq.commander");
    CHECK(PostOf(state, "ashe") == "squad1.guard");
    CHECK(PostOf(state, "lydia") == "squad2.guard");
    CHECK(PostOf(state, "neisa") == "squad3.guard");
    CHECK(PostOf(state, "auri") == "squad1.archer");
    CHECK(PostOf(state, "onean") == "infirmary.chief");
    CHECK(PostOf(state, "aphrodelyn") == "regiment2.commander");
    CHECK(PostOf(state, "sofia") == "intel.head");
    CHECK(PostOf(state, "altair") == "detachment.attache");
    CHECK(PostOf(state, "brelyna") == "reserve.reservist");
    CHECK(PostOf(state, "toccata") == "reserve.reservist");
    CHECK(PostOf(state, "yuki").empty());
    CHECK(PostOf(state, "lucia").empty());
    CHECK(PostOf(state, "mjoll").empty());
    CHECK(PostOf(state, "serana").empty());   // not joined: no post
    CHECK(state.FindMember("ashe")->status == MemberStatus::Active);

    // members who had not joined: not joined + planned post (mapped; removed or taken posts give no plan)
    CHECK(state.FindMember("serana")->status == MemberStatus::NotJoined);
    CHECK(state.FindMember("khione")->status == MemberStatus::NotJoined);
    CHECK(Extra(state, "serana")->plannedPost == "staff.chief");
    CHECK(Extra(state, "khione")->plannedPost == "squad1.mage");
    CHECK(Extra(state, "lenora")->plannedPost == "logistics.head");
    CHECK(Extra(state, "victoria")->plannedPost == "squad2.archer");
    CHECK(Extra(state, "celyria")->plannedPost == "squad2.mage");
    CHECK(Extra(state, "valerica")->plannedPost.empty());   // Senior Staff Officer: removed
    CHECK(Extra(state, "astara")->plannedPost.empty());     // clerk: removed
    CHECK(Extra(state, "reverie")->plannedPost.empty());    // squad2.melee -> guard, held by Lydia
    CHECK(Extra(state, "jordis")->plannedPost.empty());     // squad3.melee -> guard, held by Neisa
    // definitions come from the legacy table, Chinese names inline
    CHECK(Extra(state, "serana")->nameZh == "瑟拉娜");
    CHECK(Extra(state, "serana")->identityFaction == "SW_ID_Serana");
    CHECK(Extra(state, "aphrodelyn")->forms.size() == 2);
    // a preset member the save never stored: added as not joined with her planned post
    REQUIRE(state.FindMember("secunda"));
    CHECK(state.FindMember("secunda")->status == MemberStatus::NotJoined);
    CHECK(Extra(state, "secunda")->plannedPost == "squad3.mage");

    // history: renamed posts recorded under the migration order
    CHECK(std::ranges::any_of(state.postHistory, [](const PostRecord& p) {
        return p.order == 4 && p.member == "ashe" && p.post == "squad1.guard" && p.change == ChangeKind::Transferred;
    }));
    CHECK(std::ranges::any_of(state.postHistory, [](const PostRecord& p) {
        return p.order == 4 && p.member == "yuki" && p.post == "intel.scout" && p.change == ChangeKind::Dismissed;
    }));

    // the composed roster: all 26 people of the old preset plus the two enlisted in game, no errors
    ValidationReport composed;
    const auto       roster = Compose(preset, state, composed);
    CHECK(composed.Count(Severity::Error) == 0);
    CHECK(roster.members.size() == 28);
    for (const auto& lm : legacy) {
        CHECK(roster.FindMember(lm.member.id) != nullptr);
    }
    RankSystem ranks(roster);
    CHECK(ranks.RankOf("serana")->code == "R8");
    CHECK(ranks.RankOf("yuki")->code == "R1");
    PostSystem posts(roster);
    CHECK(posts.ChiefOf("squad1")->id == "ashe");
    CHECK(posts.ChiefOf("regiment2")->id == "aphrodelyn");
    CHECK(posts.HoldersOf("staff.chief").empty());   // Serana planned, not holding

    // a migrated save re-encodes as schema 4 and decodes unchanged
    WarbandState     back;
    ValidationReport again;
    REQUIRE(Data::Decode(Data::Encode(state), back, again, { &preset, &legacy }) == Data::DecodeResult::Ok);
    CHECK_FALSE(again.Has("C07"));
    CHECK_FALSE(again.Has("C09"));
    CHECK(back == state);
}

TEST_CASE("Migration then Prussia import: planned posts again, members in the warband keep theirs", "[migration][plan]")
{
    const auto       preset = Preset();
    const auto       legacy = Tests::LegacyMembers();
    WarbandState     state;
    ValidationReport report;
    REQUIRE(Data::Decode(Sample().Text(), state, report, { &preset, &legacy }) == Data::DecodeResult::Ok);
    const auto result = Execute(state, preset, ImportPlanCmd{ Tests::Prussia() }, GameDate{ 150.0f, 201, 8, 5 });
    REQUIRE(result.Ok());
    CHECK(result.Has("cmd.info.planKeeps"));
    CHECK(PostOf(state, "ashe") == "squad1.guard");                 // active: unchanged
    CHECK(Extra(state, "jordis")->plannedPost == "squad1.guard");   // planned again (held by Ashe for now)
    CHECK(Extra(state, "valerica")->plannedPost == "admin.president");
    CHECK(Extra(state, "reverie")->plannedPost == "squad4.guard");
    CHECK(state.extraMembers.size() == 27);   // no duplicates: 25 legacy + Lucia + Mjoll
}
TEST_CASE("Preset members the old save never stored get their rank on the nine-rank ladder", "[migration][ranks]")
{
    // altair (R9) and recorder (R10) are in the v0.2 table but missing from the save. Their 13-rank codes
    // must be converted like every other rank: R9 is the Captain's rank on the nine-rank ladder.
    const auto preset = Preset();
    const auto legacy = Tests::LegacyMembers();
    auto       doc = nlohmann::json::parse(Sample().Text());
    const auto without = [&](const char* a_array, const char* a_key) {
        auto kept = nlohmann::json::array();
        for (const auto& o : doc[a_array]) {
            if (o[a_key] != "altair" && o[a_key] != "recorder") kept.push_back(o);
        }
        doc[a_array] = std::move(kept);
    };
    without("members", "id");
    without("assignments", "member");
    WarbandState     state;
    ValidationReport report;
    REQUIRE(Data::Decode(doc.dump(), state, report, { &preset, &legacy }) == Data::DecodeResult::Ok);

    const auto rankOf = [&](std::string_view a_member) -> std::string {
        const auto it = std::ranges::find(state.grants, a_member, &RankGrant::member);
        return it == state.grants.end() ? std::string{} : it->rank;
    };
    CHECK(rankOf("altair") == "R6");     // was R9 (Major) on the old ladder
    CHECK(rankOf("recorder") == "R7");   // was R10
    CHECK(rankOf("altair") != "R9");     // never the supreme rank

    const auto last = [&](std::string_view a_member) -> std::string {
        std::string to;
        for (const auto& r : state.rankHistory) {
            if (r.member == a_member) to = r.to;
        }
        return to;
    };
    CHECK(last("altair") == "R6");
    CHECK(last("recorder") == "R7");

    // and the result is a valid roster: every granted rank exists on the ladder
    ValidationReport composed;
    const auto       roster = Compose(preset, state, composed);
    CHECK(composed.Count(Severity::Error) == 0);
    RankSystem ranks(roster);
    CHECK(ranks.RankOf("altair") != nullptr);
    CHECK(ranks.RankOf("altair")->category != RankCategory::Supreme);
}

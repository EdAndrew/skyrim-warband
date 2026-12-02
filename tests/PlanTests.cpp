#include <catch2/catch_test_macros.hpp>

#include "Helpers.h"
#include "domain/Names.h"
#include "domain/Plan.h"

using namespace SW;
using namespace SW::Domain;
using nlohmann::json;

namespace
{
    Roster Preset()
    {
        ValidationReport report;
        return Data::LoadPreset(Tests::DataDir(), "default", report);
    }
}

TEST_CASE("The Prussia plan parses: generic base, one renamed post, 25 planned members", "[plan]")
{
    ValidationReport report;
    const auto       plan = Data::ReadPlan(Tests::SourceDir() / "plans" / "prussia.json", report);
    REQUIRE(plan);
    CHECK(report.issues.empty());
    CHECK(plan->id == "prussia");
    CHECK(plan->name == "The Prussia");
    CHECK(plan->nameZh == "天际普鲁士");
    CHECK(plan->hasStructure);
    CHECK(plan->baseGeneric);
    REQUIRE(plan->posts.size() == 1);
    CHECK(plan->posts[0].id == "detachment.attache");
    CHECK(plan->posts[0].name == "Attaché to Jorrvaskr");
    CHECK(plan->posts[0].nameZh == "驻月瓦斯卡武官");
    CHECK(plan->hasStaffing);
    REQUIRE(plan->members.size() == 24);

    const auto preset = Preset();
    for (const auto& pm : plan->members) {
        CHECK(pm.member.status == MemberStatus::NotJoined);
        CHECK_FALSE(pm.member.nameZh.empty());
        CHECK_FALSE(pm.member.bio.empty());
        CHECK_FALSE(pm.member.bioZh.empty());
        CHECK(preset.FindPost(pm.member.plannedPost) != nullptr);
        CHECK((pm.rank.empty() || preset.FindRank(pm.rank) != nullptr));
    }
    const auto find = [&](std::string_view a_id) { return &*std::ranges::find_if(plan->members, [&](const PlanMember& m) { return m.member.id == a_id; }); };
    CHECK(find("valerica")->member.plannedPost == "admin.president");
    CHECK(find("ashe")->member.plannedPost == "regiment.commander");
    CHECK(find("ashe")->rank == "R6");
    CHECK(find("aphrodelyn")->member.forms.size() == 2);
    CHECK(find("aphrodelyn")->member.titleZh == "龙娘");
    CHECK(find("khione")->member.forms.empty());
    CHECK(find("khione")->member.nexusId == 67710u);
    CHECK(find("sofia")->member.identityFaction == "SW_ID_Sofia");
    CHECK_FALSE(find("sofia")->member.notes.empty());
    CHECK(find("yuki")->member.plannedPost == "squad3.archer");
    // squads 5 and 6 stay empty
    for (const auto& pm : plan->members) {
        CHECK_FALSE(pm.member.plannedPost.starts_with("squad5"));
        CHECK_FALSE(pm.member.plannedPost.starts_with("squad6"));
    }
}

TEST_CASE("Plan parsing reports problems and keeps the rest", "[plan]")
{
    ValidationReport report;
    CHECK_FALSE(Data::ParsePlan(json::parse(R"({"format":"something-else","version":1})"), report));
    CHECK_FALSE(Data::ParsePlan(json::parse(R"({"format":"skyrim-warband-plan","version":9})"), report));
    CHECK(report.Has("P01"));

    ValidationReport issues;
    const auto       plan = Data::ParsePlan(json::parse(R"({"format":"skyrim-warband-plan","version":1,"id":"x",
        "staffing":{"members":[
            {"id":"a","name":"Plain Name","forms":["Good.esp|0x000800","broken"],"track":"wizard"},
            {"id":"a","name":{"en":"Duplicate"}},
            {"name":{"en":"No id"}},
            {"id":"b","name":{"en":"B","zh":"乙"},"bio":{"en":"Bio","zh":"简介"},"identity":"SW_ID_Sofia","rank":"R3","plannedPost":"intel.head"}]}})"),
        issues);
    REQUIRE(plan);
    CHECK_FALSE(plan->hasStructure);
    CHECK(plan->name == "x");
    REQUIRE(plan->members.size() == 2);
    CHECK(plan->members[0].member.name == "Plain Name");
    CHECK(plan->members[0].member.nameZh.empty());
    CHECK(plan->members[0].member.forms.size() == 1);
    CHECK(plan->members[1].member.nameZh == "乙");
    CHECK(plan->members[1].member.bioZh == "简介");
    CHECK(plan->members[1].member.identityFaction == "SW_ID_Sofia");
    CHECK(plan->members[1].rank == "R2");
    CHECK(issues.Has("P02"));
    CHECK(issues.Has("P03"));
    CHECK(issues.Has("P04"));
    CHECK(issues.Has("P05"));
}

TEST_CASE("Structure: overrides on the generic base", "[plan]")
{
    const auto preset = Preset();
    Plan       plan;
    plan.hasStructure = true;
    plan.baseGeneric = true;
    plan.removeUnits = { "regiment2", "nowhere" };
    PlanUnit renamed;
    renamed.id = "regiment";
    renamed.name = "Dragonblood Regiment";
    renamed.nameZh = "龙血军团";
    PlanUnit added;
    added.id = "guards";
    added.name = "Household Guard";
    added.parent = "hq";
    added.kind = UnitKind::Squad;
    plan.units = { renamed, added };
    PlanPost moved;
    moved.id = "intel.head";
    moved.type = "director";
    moved.slots = 2;
    PlanPost fresh;
    fresh.id = "guards.captain";
    fresh.unit = "guards";
    fresh.name = "Captain";
    fresh.type = "squadLeader";
    fresh.chief = true;
    PlanPost orphan;
    orphan.id = "orphan";
    plan.posts = { moved, fresh, orphan };

    const auto s = BuildStructure(plan, preset.units, preset.posts);
    const auto unit = [&](std::string_view id) { auto it = std::ranges::find(s.units, id, &Unit::id); return it == s.units.end() ? nullptr : &*it; };
    const auto post = [&](std::string_view id) { auto it = std::ranges::find(s.posts, id, &Post::id); return it == s.posts.end() ? nullptr : &*it; };
    CHECK(unit("regiment2") == nullptr);
    CHECK(unit("squad4") == nullptr);   // sub-units go with their parent
    CHECK(post("squad6.mage") == nullptr);
    REQUIRE(unit("regiment"));
    CHECK(unit("regiment")->nameZh == "龙血军团");
    CHECK(post("regiment.commander")->num == 0);   // its unit was renamed: generic line of its type
    CHECK(post("squad1.guard")->num == 35);        // sub-unit posts keep their lines
    REQUIRE(post("guards.captain"));
    CHECK(post("guards.captain")->num == 0);
    CHECK(post("guards.captain")->chief);
    CHECK(post("intel.head")->num == 9);           // not renamed: keeps its number
    CHECK(post("intel.head")->slots == 2);
    CHECK(post("orphan") == nullptr);
    CHECK(s.changes == 5);   // remove regiment2, rename regiment, add guards, change intel.head, add the captain
    CHECK(std::ranges::any_of(s.issues, [](const StructureIssue& i) { return i.key == "cmd.warn.planUnknownUnit" && i.id == "nowhere"; }));
    CHECK(std::ranges::any_of(s.issues, [](const StructureIssue& i) { return i.key == "cmd.warn.planPostWithoutUnit" && i.id == "orphan"; }));
}

TEST_CASE("Structure: a full custom structure", "[plan]")
{
    const auto preset = Preset();
    ValidationReport report;
    const auto       plan = Data::ParsePlan(json::parse(R"({"format":"skyrim-warband-plan","version":1,"id":"tiny",
        "structure":{"units":[{"id":"hq","name":{"en":"Camp","zh":"营地"}},{"id":"band","name":"Band","parent":"hq","kind":"squad"}],
                     "posts":[{"id":"hq.commander"},{"id":"band.blade","unit":"band","name":"Blade","type":"melee","slots":3},
                              {"id":"band.odd","unit":"band","type":"juggler"}]}})"),
        report);
    REQUIRE(plan);
    CHECK_FALSE(plan->baseGeneric);
    const auto s = BuildStructure(*plan, preset.units, preset.posts);
    REQUIRE(s.units.size() == 2);
    REQUIRE(s.posts.size() == 3);
    CHECK(s.units[0].nameZh == "营地");
    CHECK(s.posts[0].id == "hq.commander");
    CHECK(s.posts[0].num == 1);   // identical to the generic post
    CHECK(s.posts[1].num == 0);
    CHECK(s.posts[1].slots == 3);
    CHECK(s.posts[2].type == "other");
    CHECK(Names::PostTypeCode(s.posts[1].type) == 113);
}

TEST_CASE("Plan files are listed from a folder; legacy members load", "[plan]")
{
    const auto files = Data::ListPlans(Tests::SourceDir() / "plans");
    REQUIRE(files.size() == 1);
    CHECK(files[0].path.filename() == "prussia.json");
    CHECK(files[0].plan.has_value());
    CHECK(Data::ListPlans(Tests::SourceDir() / "no-such-folder").empty());

    const auto legacy = Tests::LegacyMembers();
    REQUIRE(legacy.size() == 25);
    const auto serana = std::ranges::find_if(legacy, [](const PlanMember& m) { return m.member.id == "serana"; });
    REQUIRE(serana != legacy.end());
    CHECK(serana->member.plannedPost == "staff.chief");
    CHECK(serana->rank == "R12");  // legacy-0.2 table keeps its original 13-rank codes
    const auto yuki = std::ranges::find_if(legacy, [](const PlanMember& m) { return m.member.id == "yuki"; });
    CHECK(yuki->member.plannedPost == "intel.scout");   // v0.2 post id, mapped by the migration
}

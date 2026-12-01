#include <catch2/catch_test_macros.hpp>

#include "Helpers.h"
#include "domain/Commands.h"
#include "domain/Stations.h"

using namespace SW;
using namespace SW::Domain;

namespace
{
    const GameDate kDay{ 50.0f, 201, 8, 3 };

    // hq -> dept -> team; a: dept.head, b: dept.clerk, e: team.lead, c: unassigned, d: designate (dept.scout)
    struct StationWorld
    {
        Roster       preset;
        WarbandState state;

        StationWorld()
        {
            Tests::Fixture fx;
            fx.members["members"].push_back({ { "id", "e" }, { "name", "E" } });
            fx.units["units"].push_back({ { "id", "team" }, { "name", "Team" }, { "kind", "squad" }, { "parent", "dept" } });
            fx.posts["posts"].push_back({ { "id", "team.lead" }, { "num", 4 }, { "unit", "team" }, { "name", "Lead" }, { "grade", "squad" }, { "chief", true } });
            fx.posts["posts"].push_back({ { "id", "team.member" }, { "num", 5 }, { "unit", "team" }, { "name", "Member" }, { "grade", "soldier" }, { "slots", 2 } });
            fx.assignments["assignments"].push_back({ { "member", "e" }, { "post", "team.lead" } });
            ValidationReport report;
            preset = fx.Build(report);
            REQUIRE(report.Count(Severity::Error) == 0);
            state = InitialState(preset, GameDate{ 10.0f, 201, 7, 1 }, "test", "1");
        }

        CommandResult Run(const Command& a_cmd) { return Execute(state, preset, a_cmd, kDay); }

        Roster View() const
        {
            ValidationReport report;
            return Compose(preset, state, report);
        }

        std::string Resolved(std::string_view a_member) const
        {
            const auto r = ResolveStation(View(), state, a_member);
            return r ? r->station : std::string{};
        }

        std::string Create(const std::string& a_name, std::uint32_t a_marker)
        {
            const auto r = Run(CreateStationCmd{ a_name, StationPlace{ a_marker, a_name + " Location", a_name + " Cell", 1.0f, 2.0f, 3.0f } });
            REQUIRE(r.Ok());
            return state.stations.back().id;
        }
    };
}

TEST_CASE("Stations: the first station becomes the headquarters, everyone is posted", "[stations]")
{
    StationWorld w;
    CHECK(w.Resolved("b").empty());
    CHECK(DutyOf(w.View(), w.state, "b", false) == DutyStatus::NotPosted);

    const auto r = w.Run(CreateStationCmd{ "  Breezehome ", StationPlace{ 0xFF000801, "Whiterun", "Breezehome", 1, 2, 3 } });
    REQUIRE(r.Ok());
    CHECK(r.kind == OrderKind::CreateStation);
    CHECK(r.orderNumber == 2);
    REQUIRE(w.state.stations.size() == 1);
    CHECK(w.state.stations[0].id == "st1");
    CHECK(w.state.stations[0].name == "Breezehome");   // trimmed
    CHECK(w.state.stations[0].markerFormId == 0xFF000801);
    CHECK(UnitStationOf(w.state, "hq") == "st1");
    CHECK(std::ranges::find(r.args, std::pair<std::string, std::string>{ "hqUnit", "hq" }) != r.args.end());
    CHECK(r.Has("cmd.info.stationFollowers"));

    for (const auto* m : { "a", "b", "c", "e" }) {
        CHECK(w.Resolved(m) == "st1");
    }
    const auto viaRoot = ResolveStation(w.View(), w.state, "c");   // unassigned: personal -> root
    REQUIRE(viaRoot);
    CHECK(viaRoot->source == StationSource::Unit);
    CHECK(viaRoot->unit == "hq");

    // the second station does not touch the headquarters
    const auto r2 = w.Run(CreateStationCmd{ "Barracks", {} });
    REQUIRE(r2.Ok());
    CHECK(w.state.stations.back().id == "st2");
    CHECK(UnitStationOf(w.state, "hq") == "st1");
    CHECK(std::ranges::none_of(r2.args, [](const auto& a) { return a.first == "hqUnit"; }));
    CHECK_FALSE(r2.Has("cmd.info.stationFollowers"));
}

TEST_CASE("Stations: resolution order personal > unit > parent > root", "[stations]")
{
    StationWorld w;
    const auto   hq = w.Create("HQ", 1);
    const auto   dept = w.Create("Dept House", 2);
    const auto   team = w.Create("Team Camp", 3);
    const auto   home = w.Create("Home", 4);

    REQUIRE(w.Run(SetUnitStationCmd{ "dept", dept }).Ok());
    CHECK(w.Resolved("b") == dept);   // own unit
    CHECK(w.Resolved("e") == dept);   // parent of team
    CHECK(w.Resolved("c") == hq);     // unassigned -> root

    const auto r = w.Run(SetUnitStationCmd{ "team", team });
    REQUIRE(r.Ok());
    CHECK(r.kind == OrderKind::SetUnitStation);
    CHECK(w.Resolved("e") == team);
    CHECK(w.Resolved("b") == dept);

    REQUIRE(w.Run(SetMemberStationCmd{ "e", home }).Ok());
    const auto personal = ResolveStation(w.View(), w.state, "e");
    REQUIRE(personal);
    CHECK(personal->station == home);
    CHECK(personal->source == StationSource::Personal);

    const auto list = CandidateList(w.View(), w.state, "e");
    REQUIRE(list.size() == 4);
    CHECK(list[0] == StationCandidate{ StationSource::Personal, "", home });
    CHECK(list[1] == StationCandidate{ StationSource::Unit, "team", team });
    CHECK(list[2] == StationCandidate{ StationSource::Unit, "dept", dept });
    CHECK(list[3] == StationCandidate{ StationSource::Unit, "hq", hq });

    const auto unassigned = CandidateList(w.View(), w.state, "c");
    REQUIRE(unassigned.size() == 2);
    CHECK(unassigned[1].unit == "hq");

    // clearing the unit station: the team inherits again
    REQUIRE(w.Run(SetUnitStationCmd{ "team", "" }).Ok());
    const auto inherited = ResolveUnitStation(w.View(), w.state, "team");
    REQUIRE(inherited);
    CHECK(inherited->unit == "dept");
    CHECK(inherited->station == dept);
    // clearing the personal station: the unit applies
    REQUIRE(w.Run(SetMemberStationCmd{ "e", "" }).Ok());
    CHECK(w.Resolved("e") == dept);
}

TEST_CASE("Stations: a transfer changes the resolved station, the personal one stays", "[stations]")
{
    StationWorld w;
    const auto   hq = w.Create("HQ", 1);
    const auto   dept = w.Create("Dept House", 2);
    const auto   team = w.Create("Team Camp", 3);
    REQUIRE(w.Run(SetUnitStationCmd{ "dept", dept }).Ok());
    REQUIRE(w.Run(SetUnitStationCmd{ "team", team }).Ok());

    CHECK(w.Resolved("b") == dept);
    REQUIRE(w.Run(AssignCmd{ "b", "team.member" }).Ok());
    CHECK(w.Resolved("b") == team);
    REQUIRE(w.Run(UnassignCmd{ "b" }).Ok());
    CHECK(w.Resolved("b") == hq);

    REQUIRE(w.Run(SetMemberStationCmd{ "c", dept }).Ok());
    REQUIRE(w.Run(AssignCmd{ "c", "team.member" }).Ok());
    CHECK(w.Resolved("c") == dept);   // personal station is not affected by transfers
}

TEST_CASE("Stations: removing a station clears every reference in one order", "[stations]")
{
    StationWorld w;
    const auto   hq = w.Create("HQ", 1);
    const auto   dept = w.Create("Dept House", 2);
    REQUIRE(w.Run(SetUnitStationCmd{ "dept", dept }).Ok());
    REQUIRE(w.Run(SetMemberStationCmd{ "c", dept }).Ok());
    const int orders = static_cast<int>(w.state.orders.size());

    const auto r = w.Run(RemoveStationCmd{ dept });
    REQUIRE(r.Ok());
    CHECK(r.kind == OrderKind::RemoveStation);
    CHECK(static_cast<int>(w.state.orders.size()) == orders + 1);
    CHECK(FindStation(w.state, dept) == nullptr);
    CHECK(std::ranges::find(r.args, std::pair<std::string, std::string>{ "unitList", "dept" }) != r.args.end());
    CHECK(std::ranges::find(r.args, std::pair<std::string, std::string>{ "memberList", "c" }) != r.args.end());
    CHECK(std::ranges::find(r.args, std::pair<std::string, std::string>{ "stationName", "Dept House" }) != r.args.end());
    CHECK(r.Has("cmd.info.stationFollowers"));
    CHECK(w.state.memberStations.empty());
    CHECK(UnitStationOf(w.state, "dept").empty());
    for (const auto* m : { "a", "b", "c", "e" }) {
        CHECK(w.Resolved(m) == hq);
    }

    // removing the headquarters: nobody is posted any more; ids are not reused
    REQUIRE(w.Run(RemoveStationCmd{ hq }).Ok());
    CHECK(w.Resolved("b").empty());
    CHECK(w.Create("New", 5) == "st3");
}

TEST_CASE("Stations: references to deleted stations are ignored", "[stations]")
{
    StationWorld w;
    const auto   hq = w.Create("HQ", 1);
    w.state.unitStations.emplace_back("dept", "st99");
    w.state.memberStations.emplace_back("b", "st98");
    CHECK(w.Resolved("b") == hq);
    CHECK(UnitStationOf(w.state, "dept").empty());
    CHECK(MemberStationOf(w.state, "b").empty());
}

TEST_CASE("Stations: duty status", "[stations]")
{
    CHECK(DutyOf(false, false) == DutyStatus::NotPosted);
    CHECK(DutyOf(true, false) == DutyStatus::Posted);
    CHECK(DutyOf(true, true) == DutyStatus::OnDuty);
    CHECK(DutyOf(false, true) == DutyStatus::OnDuty);

    StationWorld w;
    CHECK(DutyOf(w.View(), w.state, "b", true) == DutyStatus::OnDuty);
    w.Create("HQ", 1);
    CHECK(DutyOf(w.View(), w.state, "b", false) == DutyStatus::Posted);
    CHECK(DutyOf(w.View(), w.state, "b", true) == DutyStatus::OnDuty);
}

TEST_CASE("Station commands: errors and previews", "[stations][commands]")
{
    StationWorld w;
    CHECK(w.Run(CreateStationCmd{ "   ", {} }).Has("cmd.err.emptyName"));
    CHECK(w.state.stations.empty());
    CHECK(w.state.orders.size() == 1);

    const auto st = w.Create("HQ", 1);
    CHECK(w.Run(RenameStationCmd{ "st9", "X" }).Has("cmd.err.unknownStation"));
    CHECK(w.Run(RenameStationCmd{ st, "HQ" }).Has("cmd.err.sameName"));
    CHECK(w.Run(RenameStationCmd{ st, "" }).Has("cmd.err.emptyName"));
    CHECK(w.Run(MoveStationCmd{ "st9", {} }).Has("cmd.err.unknownStation"));
    CHECK(w.Run(RemoveStationCmd{ "st9" }).Has("cmd.err.unknownStation"));
    CHECK(w.Run(SetUnitStationCmd{ "nowhere", st }).Has("cmd.err.unknownUnit"));
    CHECK(w.Run(SetUnitStationCmd{ "hq", "st9" }).Has("cmd.err.unknownStation"));
    CHECK(w.Run(SetUnitStationCmd{ "hq", st }).Has("cmd.err.sameStation"));
    CHECK(w.Run(SetUnitStationCmd{ "dept", "" }).Has("cmd.err.sameStation"));
    CHECK(w.Run(SetMemberStationCmd{ "nobody", st }).Has("cmd.err.unknownMember"));
    CHECK(w.Run(SetMemberStationCmd{ "b", "" }).Has("cmd.err.sameStation"));
    CHECK(w.state.orders.size() == 2);   // founding + create

    // Check() previews without changing the state
    const auto before = w.state;
    const auto preview = Check(w.state, w.preset, RenameStationCmd{ st, "Breezehome" }, kDay);
    CHECK(preview.Ok());
    CHECK(preview.orderNumber == 3);
    CHECK(w.state == before);

    const auto rename = w.Run(RenameStationCmd{ st, "Breezehome" });
    REQUIRE(rename.Ok());
    CHECK(rename.kind == OrderKind::RenameStation);
    CHECK(w.state.stations[0].name == "Breezehome");

    const auto move = w.Run(MoveStationCmd{ st, StationPlace{ 0xFF000900, "Riverwood", "Riverwood", 7, 8, 9 } });
    REQUIRE(move.Ok());
    CHECK(move.kind == OrderKind::MoveStation);
    CHECK(w.state.stations[0].markerFormId == 0xFF000900);
    CHECK(w.state.stations[0].location == "Riverwood");
    CHECK(w.state.stations[0].z == 9.0f);

    const auto post = w.Run(SetMemberStationCmd{ "d", st });   // not joined yet: allowed, nobody moves
    REQUIRE(post.Ok());
    CHECK(post.kind == OrderKind::SetMemberStation);
    CHECK_FALSE(post.Has("cmd.info.stationFollowers"));
}

TEST_CASE("Stations: co-save round trip and tolerant decoding", "[stations][codec]")
{
    StationWorld w;
    const auto   hq = w.Create("Breezehome", 0xFF000801);
    const auto   dept = w.Create("Dept House", 0xFF000802);
    REQUIRE(w.Run(SetUnitStationCmd{ "dept", dept }).Ok());
    REQUIRE(w.Run(SetMemberStationCmd{ "c", dept }).Ok());
    w.state.parkingMarker = 0xFF0007FF;

    const auto       text = Data::Encode(w.state);
    WarbandState     back;
    ValidationReport report;
    REQUIRE(Data::Decode(text, back, report) == Data::DecodeResult::Ok);
    CHECK(back == w.state);
    CHECK(back.stations.size() == 2);
    CHECK(back.stations[0].markerFormId == 0xFF000801);
    CHECK(back.parkingMarker == 0xFF0007FF);
    CHECK(back.nextStation == 3);
    CHECK(Data::Encode(back) == text);

    // older co-save without station fields: everything empty
    auto doc = nlohmann::json::parse(text);
    for (const auto* key : { "stations", "unitStations", "memberStations", "parkingMarker", "nextStation" }) {
        doc.erase(key);
    }
    WarbandState old;
    REQUIRE(Data::Decode(doc.dump(), old, report) == Data::DecodeResult::Ok);
    CHECK(old.stations.empty());
    CHECK(old.unitStations.empty());
    CHECK(old.memberStations.empty());
    CHECK(old.parkingMarker == 0);
    CHECK(old.nextStation == 1);

    // damaged entries are skipped; nextStation never goes below the highest id
    doc = nlohmann::json::parse(text);
    doc["nextStation"] = 1;
    doc["unitStations"].push_back(42);
    doc["stations"].push_back({ { "name", "no id" } });
    WarbandState damaged;
    REQUIRE(Data::Decode(doc.dump(), damaged, report) == Data::DecodeResult::Ok);
    CHECK(damaged.stations.size() == 2);
    CHECK(damaged.unitStations.size() == w.state.unitStations.size());   // the bad entry is skipped
    CHECK(damaged.nextStation == 3);
    CHECK(NextStationId(damaged) == "st3");
    (void)hq;
}
TEST_CASE("Members at a station follow the layered resolution", "[stations]")
{
    StationWorld w;
    const auto   home = w.Create("Home", 0xFF000801);   // first station = headquarters: everybody lives here
    const auto   camp = w.Create("Camp", 0xFF000802);
    const auto   at = [&](const std::string& a_station) { return MembersAt(w.View(), w.state, a_station); };
    const auto   has = [](const std::vector<std::string>& a_list, const char* a_id) { return std::ranges::find(a_list, a_id) != a_list.end(); };

    CHECK(at(home).size() >= 3);
    CHECK(at(camp).empty());

    REQUIRE(w.Run(SetUnitStationCmd{ "team", camp }).Ok());
    CHECK(has(at(camp), "e"));            // the team lead follows her unit
    CHECK_FALSE(has(at(home), "e"));
    REQUIRE(w.Run(SetMemberStationCmd{ "e", home }).Ok());   // a personal station beats the unit
    CHECK(has(at(home), "e"));
    CHECK(at(camp).empty());
}

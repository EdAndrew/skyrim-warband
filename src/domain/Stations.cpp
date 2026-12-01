#include "domain/Stations.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <functional>
#include <unordered_map>

#include "domain/StationCommands.h"

namespace SW::Domain
{
    void Station::SetPlace(const StationPlace& a_place)
    {
        markerFormId = a_place.markerFormId;
        location = a_place.location;
        cell = a_place.cell;
        x = a_place.x;
        y = a_place.y;
        z = a_place.z;
    }

    StationPlace Station::Place() const { return { markerFormId, location, cell, x, y, z }; }

    const Station* FindStation(const WarbandState& a_state, std::string_view a_id)
    {
        if (a_id.empty()) {
            return nullptr;
        }
        const auto it = std::ranges::find(a_state.stations, a_id, &Station::id);
        return it == a_state.stations.end() ? nullptr : &*it;
    }

    namespace
    {
        std::string ValidEntry(const WarbandState& a_state, const std::vector<std::pair<std::string, std::string>>& a_map, std::string_view a_key)
        {
            for (const auto& [key, station] : a_map) {
                if (key == a_key) {
                    return FindStation(a_state, station) ? station : std::string{};
                }
            }
            return {};
        }

        constexpr int kMaxDepth = 32;   // guards against a damaged unit tree with a cycle
    }

    std::string UnitStationOf(const WarbandState& a_state, std::string_view a_unit) { return ValidEntry(a_state, a_state.unitStations, a_unit); }
    std::string MemberStationOf(const WarbandState& a_state, std::string_view a_member) { return ValidEntry(a_state, a_state.memberStations, a_member); }

    const Unit* RootUnit(const Roster& a_roster)
    {
        for (const auto& unit : a_roster.units) {
            if (unit.parent.empty()) {
                return &unit;
            }
        }
        return nullptr;
    }

    std::string NextStationId(const WarbandState& a_state)
    {
        int n = std::max(1, a_state.nextStation);
        while (FindStation(a_state, "st" + std::to_string(n))) {
            ++n;
        }
        return "st" + std::to_string(n);
    }

    namespace
    {
        std::vector<std::string> ChainFrom(const Roster& a_roster, std::string a_unit)
        {
            std::vector<std::string> chain;
            for (int depth = 0; depth < kMaxDepth && !a_unit.empty(); ++depth) {
                const auto* unit = a_roster.FindUnit(a_unit);
                if (!unit || std::ranges::find(chain, a_unit) != chain.end()) {
                    break;
                }
                chain.push_back(a_unit);
                a_unit = unit->parent;
            }
            return chain;
        }
    }

    std::vector<std::string> UnitChainOf(const Roster& a_roster, std::string_view a_member)
    {
        const auto it = std::ranges::find(a_roster.assignments, a_member, &Assignment::member);
        if (it == a_roster.assignments.end()) {
            return {};
        }
        const auto* post = a_roster.FindPost(it->post);
        return post ? ChainFrom(a_roster, post->unit) : std::vector<std::string>{};
    }

    std::vector<StationCandidate> CandidateList(const Roster& a_roster, const WarbandState& a_state, std::string_view a_member)
    {
        std::vector<StationCandidate> list;
        list.push_back({ StationSource::Personal, {}, MemberStationOf(a_state, a_member) });
        auto chain = UnitChainOf(a_roster, a_member);
        if (chain.empty()) {
            if (const auto* root = RootUnit(a_roster)) {
                chain.push_back(root->id);
            }
        }
        for (const auto& unit : chain) {
            list.push_back({ StationSource::Unit, unit, UnitStationOf(a_state, unit) });
        }
        return list;
    }

    std::optional<StationCandidate> ResolveStation(const Roster& a_roster, const WarbandState& a_state, std::string_view a_member)
    {
        for (auto& candidate : CandidateList(a_roster, a_state, a_member)) {
            if (!candidate.station.empty()) {
                return candidate;
            }
        }
        return std::nullopt;
    }

    std::optional<StationCandidate> ResolveUnitStation(const Roster& a_roster, const WarbandState& a_state, std::string_view a_unit)
    {
        for (const auto& unit : ChainFrom(a_roster, std::string(a_unit))) {
            if (auto station = UnitStationOf(a_state, unit); !station.empty()) {
                return StationCandidate{ StationSource::Unit, unit, std::move(station) };
            }
        }
        return std::nullopt;
    }

    std::vector<std::string> MembersAt(const Roster& a_roster, const WarbandState& a_state, std::string_view a_station)
    {
        std::vector<std::string> ids;
        for (const auto& m : a_roster.members) {
            if (m.status != MemberStatus::Active || m.isPlayer) {
                continue;
            }
            if (const auto resolved = ResolveStation(a_roster, a_state, m.id); resolved && resolved->station == a_station) {
                ids.push_back(m.id);
            }
        }
        return ids;
    }

    DutyStatus DutyOf(bool a_hasStation, bool a_teammate)
    {
        if (a_teammate) {
            return DutyStatus::OnDuty;
        }
        return a_hasStation ? DutyStatus::Posted : DutyStatus::NotPosted;
    }

    DutyStatus DutyOf(const Roster& a_roster, const WarbandState& a_state, std::string_view a_member, bool a_teammate)
    {
        return DutyOf(ResolveStation(a_roster, a_state, a_member).has_value(), a_teammate);
    }

    // ================================================================ commands
    namespace StationCommands
    {
        namespace
        {
            using Map = std::vector<std::pair<std::string, std::string>>;

            void Error(CommandResult& r, std::string key, Args args = {}) { r.issues.push_back({ Severity::Error, std::move(key), std::move(args) }); }
            void Info(CommandResult& r, std::string key, Args args = {}) { r.issues.push_back({ Severity::Info, std::move(key), std::move(args) }); }

            std::string Trim(std::string_view a_text)
            {
                std::size_t b = 0, e = a_text.size();
                while (b < e && std::isspace(static_cast<unsigned char>(a_text[b]))) ++b;
                while (e > b && std::isspace(static_cast<unsigned char>(a_text[e - 1]))) --e;
                return std::string(a_text.substr(b, e - b));
            }

            std::string PlaceText(const StationPlace& a_place)
            {
                if (!a_place.location.empty()) return a_place.location;
                if (!a_place.cell.empty()) return a_place.cell;
                return std::format("({:.0f}, {:.0f})", a_place.x, a_place.y);
            }

            std::string Join(const std::vector<std::string>& a_ids)
            {
                std::string out;
                for (const auto& id : a_ids) {
                    out += (out.empty() ? "" : ",") + id;
                }
                return out;
            }

            void SetEntry(Map& a_map, const std::string& a_key, const std::string& a_station)
            {
                std::erase_if(a_map, [&](const auto& e) { return e.first == a_key; });
                if (!a_station.empty()) {
                    a_map.emplace_back(a_key, a_station);
                }
            }

            // Active members (not the Commander) whose resolved station differs between the two states.
            int Moved(const Roster& a_roster, const WarbandState& a_before, const WarbandState& a_after)
            {
                int n = 0;
                for (const auto& m : a_roster.members) {
                    if (m.status != MemberStatus::Active || m.isPlayer) {
                        continue;
                    }
                    const auto b = ResolveStation(a_roster, a_before, m.id);
                    const auto a = ResolveStation(a_roster, a_after, m.id);
                    if ((b ? b->station : std::string{}) != (a ? a->station : std::string{})) {
                        ++n;
                    }
                }
                return n;
            }

            // Shared tail: preview the effect, then (when applying) issue the order and mutate the state.
            void Finish(const Roster& a_roster, WarbandState& a_state, const GameDate& a_today, OrderKind a_kind, Args a_args, bool a_apply,
                CommandResult& a_result, const std::function<void(WarbandState&)>& a_mutate)
            {
                WarbandState after = a_state;
                a_mutate(after);
                if (const int n = Moved(a_roster, a_state, after); n > 0) {
                    Info(a_result, "cmd.info.stationFollowers", { { "n", std::to_string(n) } });
                }
                a_result.kind = a_kind;
                a_result.args = std::move(a_args);
                if (!a_apply) {
                    return;
                }
                a_result.orderNumber = a_state.IssueOrder(a_today, a_kind, a_result.args);
                a_mutate(a_state);
            }

            const Station* Known(const WarbandState& a_state, const std::string& a_id, CommandResult& a_result)
            {
                const auto* station = FindStation(a_state, a_id);
                if (!station) {
                    Error(a_result, "cmd.err.unknownStation", { { "station", a_id } });
                }
                return station;
            }
        }

        void Run(const Roster& a_roster, WarbandState& s, const GameDate& a_today, const CreateStationCmd& cmd, bool a_apply, CommandResult& r)
        {
            const auto name = Trim(cmd.name);
            if (name.empty()) {
                Error(r, "cmd.err.emptyName");
                return;
            }
            const auto  id = NextStationId(s);
            const auto* root = RootUnit(a_roster);
            const bool  hq = s.stations.empty() && root;   // the very first station houses the whole warband
            Args        args{ { "station", id }, { "stationName", name }, { "place", PlaceText(cmd.place) } };
            if (hq) {
                args.emplace_back("hqUnit", root->id);
            }
            const std::string rootId = root ? root->id : std::string{};
            Finish(a_roster, s, a_today, OrderKind::CreateStation, std::move(args), a_apply, r, [&](WarbandState& st) {
                Station station;
                station.id = id;
                station.name = name;
                station.SetPlace(cmd.place);
                st.stations.push_back(std::move(station));
                st.nextStation = std::stoi(id.substr(2)) + 1;
                if (hq) {
                    SetEntry(st.unitStations, rootId, id);
                }
            });
        }

        void Run(const Roster& a_roster, WarbandState& s, const GameDate& a_today, const MoveStationCmd& cmd, bool a_apply, CommandResult& r)
        {
            const auto* station = Known(s, cmd.station, r);
            if (!station) return;
            Args args{ { "station", cmd.station }, { "stationName", station->name }, { "place", PlaceText(cmd.place) } };
            Finish(a_roster, s, a_today, OrderKind::MoveStation, std::move(args), a_apply, r, [&](WarbandState& st) {
                auto it = std::ranges::find(st.stations, cmd.station, &Station::id);
                it->SetPlace(cmd.place);
            });
        }

        void Run(const Roster& a_roster, WarbandState& s, const GameDate& a_today, const RenameStationCmd& cmd, bool a_apply, CommandResult& r)
        {
            const auto* station = Known(s, cmd.station, r);
            if (!station) return;
            const auto name = Trim(cmd.name);
            if (name.empty()) {
                Error(r, "cmd.err.emptyName");
                return;
            }
            if (name == station->name) {
                Error(r, "cmd.err.sameName");
                return;
            }
            Args args{ { "station", cmd.station }, { "fromName", station->name }, { "name", name } };
            Finish(a_roster, s, a_today, OrderKind::RenameStation, std::move(args), a_apply, r, [&](WarbandState& st) {
                std::ranges::find(st.stations, cmd.station, &Station::id)->name = name;
            });
        }

        void Run(const Roster& a_roster, WarbandState& s, const GameDate& a_today, const RemoveStationCmd& cmd, bool a_apply, CommandResult& r)
        {
            const auto* station = Known(s, cmd.station, r);
            if (!station) return;
            std::vector<std::string> units, members;
            for (const auto& [unit, st] : s.unitStations) {
                if (st == cmd.station) units.push_back(unit);
            }
            for (const auto& [member, st] : s.memberStations) {
                if (st == cmd.station) members.push_back(member);
            }
            Args args{ { "station", cmd.station }, { "stationName", station->name } };
            if (!units.empty()) args.emplace_back("unitList", Join(units));
            if (!members.empty()) args.emplace_back("memberList", Join(members));
            Finish(a_roster, s, a_today, OrderKind::RemoveStation, std::move(args), a_apply, r, [&](WarbandState& st) {
                std::erase_if(st.stations, [&](const Station& x) { return x.id == cmd.station; });
                std::erase_if(st.unitStations, [&](const auto& e) { return e.second == cmd.station; });
                std::erase_if(st.memberStations, [&](const auto& e) { return e.second == cmd.station; });
            });
        }

        void Run(const Roster& a_roster, WarbandState& s, const GameDate& a_today, const SetUnitStationCmd& cmd, bool a_apply, CommandResult& r)
        {
            if (!a_roster.FindUnit(cmd.unit)) {
                Error(r, "cmd.err.unknownUnit", { { "unit", cmd.unit } });
                return;
            }
            const Station* station = nullptr;
            if (!cmd.station.empty() && !(station = Known(s, cmd.station, r))) {
                return;
            }
            const auto current = UnitStationOf(s, cmd.unit);
            if (current == cmd.station) {
                Error(r, "cmd.err.sameStation");
                return;
            }
            Args args{ { "unit", cmd.unit } };
            if (station) {
                args.emplace_back("station", cmd.station);
                args.emplace_back("stationName", station->name);
            }
            if (!current.empty()) {
                args.emplace_back("fromStation", current);
            }
            Finish(a_roster, s, a_today, OrderKind::SetUnitStation, std::move(args), a_apply, r,
                [&](WarbandState& st) { SetEntry(st.unitStations, cmd.unit, cmd.station); });
        }

        void Run(const Roster& a_roster, WarbandState& s, const GameDate& a_today, const SetMemberStationCmd& cmd, bool a_apply, CommandResult& r)
        {
            if (!a_roster.FindMember(cmd.member)) {
                Error(r, "cmd.err.unknownMember", { { "member", cmd.member } });
                return;
            }
            const Station* station = nullptr;
            if (!cmd.station.empty() && !(station = Known(s, cmd.station, r))) {
                return;
            }
            const auto current = MemberStationOf(s, cmd.member);
            if (current == cmd.station) {
                Error(r, "cmd.err.sameStation");
                return;
            }
            Args args{ { "member", cmd.member } };
            if (station) {
                args.emplace_back("station", cmd.station);
                args.emplace_back("stationName", station->name);
            }
            if (!current.empty()) {
                args.emplace_back("fromStation", current);
            }
            Finish(a_roster, s, a_today, OrderKind::SetMemberStation, std::move(args), a_apply, r,
                [&](WarbandState& st) { SetEntry(st.memberStations, cmd.member, cmd.station); });
        }
    }
}

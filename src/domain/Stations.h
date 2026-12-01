#pragma once

// Stations (v0.25): hierarchical resolution and duty status. Pure domain logic, no game dependency.
//
// Each member has a candidate list, the first entry with a valid station wins (docs/12 section 10):
//   personal station -> unit of the member's post -> parent units ... -> root unit (headquarters).
// Members without a post: personal station -> root unit. References to deleted stations are ignored.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "domain/State.h"
#include "domain/Types.h"

namespace SW::Domain
{
    enum class StationSource { Personal, Unit };

    struct StationCandidate
    {
        StationSource source{ StationSource::Personal };
        std::string   unit;      // unit id for StationSource::Unit
        std::string   station;   // empty = nothing set at this level (or a deleted station)

        friend bool operator==(const StationCandidate&, const StationCandidate&) = default;
    };

    // Dead / not installed are decided by the UI from the runtime snapshot, as before.
    enum class DutyStatus { NotPosted, Posted, OnDuty };

    [[nodiscard]] const Station* FindStation(const WarbandState& a_state, std::string_view a_id);
    [[nodiscard]] std::string    UnitStationOf(const WarbandState& a_state, std::string_view a_unit);      // direct entry, "" if none / deleted
    [[nodiscard]] std::string    MemberStationOf(const WarbandState& a_state, std::string_view a_member);  // personal entry, "" if none / deleted
    [[nodiscard]] const Unit*    RootUnit(const Roster& a_roster);
    [[nodiscard]] std::string    NextStationId(const WarbandState& a_state);

    // Unit chain of the member's post from her own unit up to the root; empty for unassigned members.
    [[nodiscard]] std::vector<std::string> UnitChainOf(const Roster& a_roster, std::string_view a_member);

    // Whole ordered candidate list (for the tooltip), including levels without a station.
    [[nodiscard]] std::vector<StationCandidate> CandidateList(const Roster& a_roster, const WarbandState& a_state, std::string_view a_member);

    // First candidate with a valid station.
    [[nodiscard]] std::optional<StationCandidate> ResolveStation(const Roster& a_roster, const WarbandState& a_state, std::string_view a_member);

    // A unit's effective station: its own or the nearest ancestor's (source = Unit, unit = where it comes from).
    [[nodiscard]] std::optional<StationCandidate> ResolveUnitStation(const Roster& a_roster, const WarbandState& a_state, std::string_view a_unit);

    // Active members (not the Commander) whose resolved station is a_station, in roster order.
    [[nodiscard]] std::vector<std::string> MembersAt(const Roster& a_roster, const WarbandState& a_state, std::string_view a_station);

    // OnDuty when the member is a player teammate, else Posted when she has a station, else NotPosted.
    [[nodiscard]] DutyStatus DutyOf(bool a_hasStation, bool a_teammate);
    [[nodiscard]] DutyStatus DutyOf(const Roster& a_roster, const WarbandState& a_state, std::string_view a_member, bool a_teammate);
}

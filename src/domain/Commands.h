#pragma once

// Warband orders (simplified 2026-11-30): five commands, no rules between posts and ranks.
// Check() previews, Execute() applies; each successful command issues one numbered order and history entries.

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "domain/Plan.h"
#include "domain/State.h"
#include "domain/Types.h"
#include "domain/Validation.h"

namespace SW::Domain
{
    struct AssignCmd    { std::string member; std::string post; };    // appoint or transfer; a full post moves its holder to unassigned
    struct UnassignCmd  { std::string member; };                      // member becomes unassigned
    struct SetRankCmd   { std::string member; std::string rank; };    // any rank (empty = remove); R9 is the Captain's
    // takes up her planned post when it is vacant; source = "dialogue" (invited in conversation) or "advanced" (Candidates page)
    struct EnlistCmd    { std::string member; std::optional<Member> newMember; std::string source; };
    struct DischargeCmd { std::string member; };
    struct ImportPlanCmd { Plan plan; };                                              // structure + planned members, one order

    // v0.25 stations (handlers in domain/StationCommands.h). Marker creation / movement happens in the game layer
    // before the command runs; the command only records the place.
    struct CreateStationCmd    { std::string name; StationPlace place; };            // the first station also becomes the root unit's
    struct MoveStationCmd      { std::string station; StationPlace place; };
    struct RenameStationCmd    { std::string station; std::string name; };
    struct RemoveStationCmd    { std::string station; };                             // units / members pointing to it lose that entry
    struct SetUnitStationCmd   { std::string unit; std::string station; };           // empty station = inherit from the parent unit
    struct SetMemberStationCmd { std::string member; std::string station; };         // empty station = follow the unit

    using Command = std::variant<AssignCmd, UnassignCmd, SetRankCmd, EnlistCmd, DischargeCmd, ImportPlanCmd,
        CreateStationCmd, MoveStationCmd, RenameStationCmd, RemoveStationCmd, SetUnitStationCmd, SetMemberStationCmd>;
    using Args = std::vector<std::pair<std::string, std::string>>;

    struct CommandIssue
    {
        Severity    severity{ Severity::Error };
        std::string key;   // localization key, e.g. "cmd.err.unknownPost"
        Args        args;
    };

    struct CommandResult
    {
        std::vector<CommandIssue> issues;
        OrderKind                 kind{ OrderKind::Custom };
        Args                      args;
        int                       orderNumber{ 0 };

        [[nodiscard]] bool Ok() const;
        [[nodiscard]] bool Has(std::string_view a_key) const;
    };

    [[nodiscard]] CommandResult Check(const WarbandState& a_state, const Roster& a_preset, const Command& a_command, const GameDate& a_today);
    CommandResult               Execute(WarbandState& a_state, const Roster& a_preset, const Command& a_command, const GameDate& a_today);
}
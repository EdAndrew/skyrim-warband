#pragma once

// Handlers of the v0.25 station commands, called from Commands.cpp (Check / Execute).
// Each successful command issues exactly one order. Errors: unknown ids, unchanged value, empty name.

#include "domain/Commands.h"

namespace SW::Domain::StationCommands
{
    void Run(const Roster& a_roster, WarbandState& a_state, const GameDate& a_today, const CreateStationCmd& a_cmd, bool a_apply, CommandResult& a_result);
    void Run(const Roster& a_roster, WarbandState& a_state, const GameDate& a_today, const MoveStationCmd& a_cmd, bool a_apply, CommandResult& a_result);
    void Run(const Roster& a_roster, WarbandState& a_state, const GameDate& a_today, const RenameStationCmd& a_cmd, bool a_apply, CommandResult& a_result);
    void Run(const Roster& a_roster, WarbandState& a_state, const GameDate& a_today, const RemoveStationCmd& a_cmd, bool a_apply, CommandResult& a_result);
    void Run(const Roster& a_roster, WarbandState& a_state, const GameDate& a_today, const SetUnitStationCmd& a_cmd, bool a_apply, CommandResult& a_result);
    void Run(const Roster& a_roster, WarbandState& a_state, const GameDate& a_today, const SetMemberStationCmd& a_cmd, bool a_apply, CommandResult& a_result);
}

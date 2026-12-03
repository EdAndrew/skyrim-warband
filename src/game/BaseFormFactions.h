#pragma once

#include "domain/FormRef.h"
#include "game/FormLookup.h"

// Faction membership written into an NPC base form (TESNPC::factions).
// Not stored in the save game: it is applied again every time the game data loads.
namespace SW::Game::BaseFormFactions
{
    enum class Change
    {
        Added,
        Updated,
        Unchanged
    };

    Change Inject(RE::TESNPC* a_npc, RE::TESFaction* a_faction, std::int8_t a_rank);
    bool   Remove(RE::TESNPC* a_npc, const RE::TESFaction* a_faction);

    [[nodiscard]] std::optional<std::int8_t> RankIn(const RE::TESNPC* a_npc, const RE::TESFaction* a_faction);

    // True when the NPC takes its factions from a template (TPLT + "Use Factions").
    [[nodiscard]] bool UsesTemplateFactions(const RE::TESNPC* a_npc);

}
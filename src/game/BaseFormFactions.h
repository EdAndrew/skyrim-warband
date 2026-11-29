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

    // ---------------------------------------------------------------- spike S-10
    struct SpikeEntry
    {
        std::string     label;
        Domain::FormRef faction;
        Domain::FormRef npc;
        std::int8_t     rank{ 0 };
    };

    struct SpikeResult
    {
        SpikeEntry  entry;
        LookupError factionError{ LookupError::None };
        LookupError npcError{ LookupError::None };
        bool        applied{ false };
        bool        templated{ false };
        std::string npcName;
    };

    // Reads Data/SKSE/Plugins/SkyrimWarband/dev/base_form_injection.json and injects every entry.
    // Must run on the main thread after kDataLoaded.
    // a_phase is only used for logging ("data loaded", "post load game", "new game").
    void RunSpikeInjection(std::string_view a_phase);

    [[nodiscard]] std::vector<SpikeResult> SpikeResults();
}
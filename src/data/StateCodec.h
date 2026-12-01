#pragma once

#include <string>

#include "domain/Plan.h"
#include "domain/State.h"
#include "domain/Validation.h"

// Text format of the co-save record: compact UTF-8 JSON with a schema version.
namespace SW::Data
{
    [[nodiscard]] std::string Encode(const Domain::WarbandState& a_state);

    enum class DecodeResult { Ok, Empty, BadJson, TooNew, Invalid };

    // What the schema 2 -> 3 migration needs besides the save itself.
    struct MigrationSources
    {
        const Domain::Roster*                  generic{ nullptr };  // current preset: generic structure and preset members
        const std::vector<Domain::PlanMember>* legacy{ nullptr };   // v0.2 preset members (presets/legacy-0.2/members.json)
    };

    // Decodes and migrates to the current schema. Never throws; problems are reported (codes C01..C08).
    [[nodiscard]] DecodeResult Decode(const std::string& a_text, Domain::WarbandState& a_state, Domain::ValidationReport& a_report,
        const MigrationSources& a_sources = {});

    // Schema 2 -> 3 on a decoded state (docs/12 section 11.2.2): the save gets the generic structure, v0.2 posts are
    // mapped to the new ones, members who had not joined keep their mapped post as planned post, v0.2 preset members
    // missing from the new preset are kept as extra members. Records one order (dated like the last order; the game
    // updates the date when the save is loaded) and returns its number (0 = nothing recorded: no generic structure given).
    int MigrateStructureV3(Domain::WarbandState& a_state, const MigrationSources& a_sources, Domain::ValidationReport& a_report);

    // v0.2 post id -> v0.25 post id ("" = removed). squadN.melee maps to squadN.guard, which the migration only
    // gives when the guard post is still vacant after the squad leaders were placed.
    [[nodiscard]] std::string MapLegacyPost(std::string_view a_post);

    [[nodiscard]] std::string_view ToString(DecodeResult a_result);
}
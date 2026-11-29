#pragma once

#include <filesystem>

#include <nlohmann/json_fwd.hpp>

#include "domain/Types.h"
#include "domain/Validation.h"

// Reads the JSON configuration into a Roster and validates it.
// Depends on nlohmann::json but not on the game, so it is unit tested.
namespace SW::Data
{
    struct Sources
    {
        nlohmann::json* ladder{ nullptr };
        nlohmann::json* members{ nullptr };
        nlohmann::json* units{ nullptr };
        nlohmann::json* posts{ nullptr };
        nlohmann::json* assignments{ nullptr };
        nlohmann::json* grants{ nullptr };
    };

    // Builds a roster from already parsed documents (missing documents are reported).
    [[nodiscard]] Domain::Roster Build(const Sources& a_sources, Domain::ValidationReport& a_report);

    // Reads <a_dataDir>/rank/ladder.json and <a_dataDir>/presets/<a_preset>/*.json.
    [[nodiscard]] Domain::Roster LoadPreset(const std::filesystem::path& a_dataDir, std::string_view a_preset, Domain::ValidationReport& a_report);
}

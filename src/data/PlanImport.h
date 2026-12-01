#pragma once

#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "domain/Plan.h"
#include "domain/Validation.h"

// Warband plan files (docs/12 section 11.3): format "skyrim-warband-plan", version 1.
// Pure parsing (no game dependency); the import itself is the ImportPlan command.
// Report codes: P01 not a plan / unreadable, P02 duplicate member id, P03 unknown value, P04 entry without id,
// P05 invalid form reference.
namespace SW::Data
{
    inline constexpr std::string_view kPlanFormat = "skyrim-warband-plan";
    inline constexpr int              kPlanVersion = 1;

    [[nodiscard]] std::optional<Domain::Plan> ParsePlan(const nlohmann::json& a_doc, Domain::ValidationReport& a_report);
    [[nodiscard]] std::optional<Domain::Plan> ReadPlan(const std::filesystem::path& a_file, Domain::ValidationReport& a_report);

    // Staffing members ("staffing.members" of a plan, also used by presets/legacy-0.2/members.json).
    [[nodiscard]] std::vector<Domain::PlanMember> ParseMembers(const nlohmann::json& a_array, Domain::ValidationReport& a_report);

    struct PlanFile
    {
        std::filesystem::path       path;
        std::optional<Domain::Plan> plan;  // nullopt: not a valid plan (see report)
        Domain::ValidationReport    report;
    };

    // All *.json files of a folder (sorted by file name); a missing folder gives an empty list.
    [[nodiscard]] std::vector<PlanFile> ListPlans(const std::filesystem::path& a_dir);

    // v0.2 preset members for the schema 2 -> 3 save migration: { "members": [ <plan member>... ] },
    // plannedPost = the member's v0.2 post id.
    [[nodiscard]] std::vector<Domain::PlanMember> LoadLegacyMembers(const std::filesystem::path& a_file, Domain::ValidationReport& a_report);
}

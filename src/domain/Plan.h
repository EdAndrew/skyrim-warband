#pragma once

// Warband plan (docs/12 section 11.3): an optional structure change and an optional staffing list.
// Parsed from JSON by data/PlanImport; imported with the ImportPlan command (domain/Commands).

#include <optional>
#include <string>
#include <vector>

#include "domain/Types.h"

namespace SW::Domain
{
    // Unit / post entries: a field that is set overrides the base entry with the same id (or fills a new one).
    struct PlanUnit
    {
        std::string                id;
        std::optional<std::string> name;
        std::optional<std::string> nameZh;
        std::optional<std::string> parent;
        std::optional<std::string> location;
        std::optional<UnitKind>    kind;
        std::optional<int>         order;
    };

    struct PlanPost
    {
        std::string                id;
        std::optional<std::string> unit;
        std::optional<std::string> name;
        std::optional<std::string> nameZh;
        std::optional<std::string> type;
        std::optional<PostGrade>   grade;
        std::optional<Role>        role;
        std::optional<int>         slots;
        std::optional<int>         order;
        std::optional<bool>        chief;
        std::optional<bool>        auxiliary;
    };

    struct PlanMember
    {
        Member      member;  // status NotJoined, plannedPost, inline zh texts
        std::string rank;    // initial rank code, empty = none
    };

    struct Plan
    {
        std::string id;
        std::string name;
        std::string nameZh;
        std::string description;
        std::string descriptionZh;

        bool                     hasStructure{ false };
        bool                     baseGeneric{ false };  // "base": "generic" - modify the generic structure; otherwise a full custom structure
        std::vector<std::string> removeUnits;           // with their posts and sub-units
        std::vector<std::string> removePosts;
        std::vector<PlanUnit>    units;
        std::vector<PlanPost>    posts;

        bool                    hasStaffing{ false };
        std::vector<PlanMember> members;
    };

    struct StructureIssue
    {
        std::string key;   // localization key (cmd.warn.*)
        std::string id;    // unit or post id
    };

    struct Structure
    {
        std::vector<Unit>           units;
        std::vector<Post>           posts;
        int                         changes{ 0 };  // entries added, changed or removed
        std::vector<StructureIssue> issues;
    };

    // Applies a plan's structure part to the generic structure (base "generic") or builds a custom one.
    // Posts that a plan adds, renames or moves get num 0: their report line is the generic line of their type
    // (the plugin's post introductions name the generic posts and cannot be changed at runtime).
    [[nodiscard]] Structure BuildStructure(const Plan& a_plan, const std::vector<Unit>& a_genericUnits, const std::vector<Post>& a_genericPosts);
}

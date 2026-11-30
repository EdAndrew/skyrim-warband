#pragma once

// Personnel (HR) and rank (RNK) commands for v0.2. Pure functions over WarbandState:
// Check() validates and previews, Execute() applies. Every successful command issues exactly one order
// and appends post / rank history. Posts and ranks stay independent: commands only warn about rank fit.

#include <optional>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include "domain/State.h"
#include "domain/Types.h"

namespace SW::Domain
{
    struct PromotionRules
    {
        std::unordered_map<std::string, int> minDaysInRank;  // rank code -> minimum game days before the next promotion
        std::string                          maxByCommand{ "R12" };
    };

    // Mode decides the slot: concurrent = secondary post, every other mode = primary post.
    struct AppointCmd   { std::string member; std::string post; AssignmentMode mode{ AssignmentMode::Formal }; };
    struct DismissCmd   { std::string member; std::string post; };
    struct SetModeCmd   { std::string member; std::string post; AssignmentMode mode{ AssignmentMode::Formal }; };
    struct EnlistCmd    { std::string member; std::optional<Member> newMember; bool confirmDesignated{ true }; };
    struct DischargeCmd { std::string member; };
    struct GrantRankCmd { std::string member; std::string rank; RankType type{ RankType::Regular }; };
    struct PromoteCmd   { std::string member; std::string rank; bool special{ false }; };

    using Command = std::variant<AppointCmd, DismissCmd, SetModeCmd, EnlistCmd, DischargeCmd, GrantRankCmd, PromoteCmd>;
    using Args = std::vector<std::pair<std::string, std::string>>;

    struct CommandIssue
    {
        Severity    severity{ Severity::Error };
        std::string key;   // localization key, e.g. "cmd.err.postFull"
        Args        args;
    };

    struct CommandResult
    {
        std::vector<CommandIssue> issues;
        OrderKind                 kind{ OrderKind::Custom };
        Args                      args;          // order arguments (see OrderText)
        int                       orderNumber{ 0 };  // number the order gets / got

        [[nodiscard]] bool Ok() const;
        [[nodiscard]] bool Has(std::string_view a_key) const;
    };

    [[nodiscard]] CommandResult Check(const WarbandState& a_state, const Roster& a_preset, const PromotionRules& a_rules, const Command& a_command, const GameDate& a_today);
    CommandResult               Execute(WarbandState& a_state, const Roster& a_preset, const PromotionRules& a_rules, const Command& a_command, const GameDate& a_today);

    // Promotion list (RNK-03 / RNK-07)
    struct PromotionStatus
    {
        std::string current;
        std::string next;      // empty when at the top of what command can grant
        int         days{ 0 };  // days in current rank (-1 unknown)
        int         minDays{ 0 };
        bool        eligible{ false };
    };
    [[nodiscard]] std::optional<PromotionStatus> Promotion(const Roster& a_roster, const PromotionRules& a_rules, std::string_view a_member, const GameDate& a_today);

    // Squad template check (HR-02): establishment posts of a squad without a holder in post.
    struct TemplateGap
    {
        std::string post;
        Role        role{ Role::Other };
        std::string designate;  // member designated for the post, if any
    };
    [[nodiscard]] std::vector<TemplateGap> SquadGaps(const Roster& a_roster, std::string_view a_unit);
}

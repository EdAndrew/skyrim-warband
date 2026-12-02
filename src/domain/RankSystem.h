#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "domain/Types.h"

namespace SW::Domain
{
    // Rank system: a rank is a label (R1..R9) with its own Lore title. No rules attached.
    class RankSystem
    {
    public:
        explicit RankSystem(const Roster& a_roster);

        [[nodiscard]] const RankGrant* GrantOf(std::string_view a_member) const;
        [[nodiscard]] const RankDef*   DefOf(std::string_view a_code) const;
        [[nodiscard]] const RankDef*   RankOf(std::string_view a_member) const;
        [[nodiscard]] std::optional<int> LevelOf(std::string_view a_member) const;

        // Localization key of a rank title, e.g. TitleKey("R8") == "rank.R8".
        // v0.31: the three title schemes (A/B/C) were retired; there is only one Lore ladder.
        [[nodiscard]] static std::string TitleKey(std::string_view a_code);

        // Badge symbols for the nine-rank ladder (pure logic, shared by UI and tests).
        [[nodiscard]] static std::string Badge(const RankDef& a_rank);

        // v0.31 migration: map a 13-rank code to the nine-rank ladder.
        // Empty = unchanged (R1, or an unknown code).
        [[nodiscard]] static std::string_view LoreRank(std::string_view a_code);

        // Etiquette order: higher rank, then earlier in rank, then earlier join date, then id. Unranked last.
        [[nodiscard]] bool EtiquetteLess(const Member& a_lhs, const Member& a_rhs) const;

    private:
        const Roster*                                     _roster;
        std::unordered_map<std::string, const RankGrant*> _grants;
    };
}

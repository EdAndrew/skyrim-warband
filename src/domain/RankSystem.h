#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "domain/Types.h"

namespace SW::Domain
{
    // Rank system: a rank is a label (R1..R13) shown with the selected title scheme. No rules attached.
    class RankSystem
    {
    public:
        explicit RankSystem(const Roster& a_roster);

        [[nodiscard]] const RankGrant* GrantOf(std::string_view a_member) const;
        [[nodiscard]] const RankDef*   DefOf(std::string_view a_code) const;
        [[nodiscard]] const RankDef*   RankOf(std::string_view a_member) const;
        [[nodiscard]] std::optional<int> LevelOf(std::string_view a_member) const;

        // Localization key of a rank title, e.g. TitleKey("R8", "A") == "rank.A.R8".
        [[nodiscard]] static std::string TitleKey(std::string_view a_code, std::string_view a_scheme);

        // Etiquette order: higher rank, then earlier in rank, then earlier join date, then id. Unranked last.
        [[nodiscard]] bool EtiquetteLess(const Member& a_lhs, const Member& a_rhs) const;

    private:
        const Roster*                                     _roster;
        std::unordered_map<std::string, const RankGrant*> _grants;
    };
}

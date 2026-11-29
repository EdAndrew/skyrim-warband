#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "domain/Types.h"

namespace SW::Domain
{
    // The only view of ranks that the post system is allowed to use.
    struct IRankQuery
    {
        virtual ~IRankQuery() = default;
        [[nodiscard]] virtual std::optional<int> LevelOf(std::string_view a_member) const = 0;
    };

    // Rank system (read-only in v0.1). Knows nothing about posts.
    class RankSystem final : public IRankQuery
    {
    public:
        explicit RankSystem(const Roster& a_roster);

        [[nodiscard]] const RankGrant* GrantOf(std::string_view a_member) const;
        [[nodiscard]] const RankDef*   DefOf(std::string_view a_code) const;
        [[nodiscard]] const RankDef*   RankOf(std::string_view a_member) const;

        [[nodiscard]] std::optional<int> LevelOf(std::string_view a_member) const override;

        // Localization key of a rank title, e.g. TitleKey("R8", "A") == "rank.A.R8".
        [[nodiscard]] static std::string TitleKey(std::string_view a_code, std::string_view a_scheme);

        // Etiquette order: higher rank, then earlier in rank (since), then earlier join date, then id.
        // Unranked members come last.
        [[nodiscard]] bool EtiquetteLess(const Member& a_lhs, const Member& a_rhs) const;

    private:
        const Roster*                                        _roster;
        std::unordered_map<std::string, const RankGrant*>     _grants;
    };
}

#include "domain/RankSystem.h"

#include <format>

namespace SW::Domain
{
    namespace
    {
        // Empty dates sort last.
        bool EarlierDate(const std::string& a_lhs, const std::string& a_rhs)
        {
            if (a_lhs.empty() != a_rhs.empty()) {
                return !a_lhs.empty();
            }
            return a_lhs < a_rhs;
        }
    }

    RankSystem::RankSystem(const Roster& a_roster) :
        _roster(&a_roster)
    {
        for (const auto& grant : a_roster.grants) {
            _grants[grant.member] = &grant;
        }
    }

    const RankGrant* RankSystem::GrantOf(std::string_view a_member) const
    {
        const auto it = _grants.find(std::string(a_member));
        return it == _grants.end() ? nullptr : it->second;
    }

    const RankDef* RankSystem::DefOf(std::string_view a_code) const
    {
        return _roster->FindRank(std::string(a_code));
    }

    const RankDef* RankSystem::RankOf(std::string_view a_member) const
    {
        const auto* grant = GrantOf(a_member);
        return grant ? DefOf(grant->rank) : nullptr;
    }

    std::optional<int> RankSystem::LevelOf(std::string_view a_member) const
    {
        const auto* rank = RankOf(a_member);
        return rank ? std::optional<int>(rank->level) : std::nullopt;
    }

    std::string RankSystem::TitleKey(std::string_view a_code, std::string_view a_scheme)
    {
        return std::format("rank.{}.{}", a_scheme, a_code);
    }

    bool RankSystem::EtiquetteLess(const Member& a_lhs, const Member& a_rhs) const
    {
        const int lhsLevel = LevelOf(a_lhs.id).value_or(0);
        const int rhsLevel = LevelOf(a_rhs.id).value_or(0);
        if (lhsLevel != rhsLevel) {
            return lhsLevel > rhsLevel;
        }
        const auto* lhsGrant = GrantOf(a_lhs.id);
        const auto* rhsGrant = GrantOf(a_rhs.id);
        const std::string lhsSince = lhsGrant ? lhsGrant->since : std::string{};
        const std::string rhsSince = rhsGrant ? rhsGrant->since : std::string{};
        if (lhsSince != rhsSince) {
            return EarlierDate(lhsSince, rhsSince);
        }
        if (a_lhs.joined != a_rhs.joined) {
            return EarlierDate(a_lhs.joined, a_rhs.joined);
        }
        return a_lhs.id < a_rhs.id;
    }
}

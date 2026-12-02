#include "domain/RankSystem.h"

#include <format>
#include <utility>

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

    std::string RankSystem::TitleKey(std::string_view a_code)
    {
        return std::format("rank.{}", a_code);
    }

    std::string_view RankSystem::LoreRank(std::string_view a_code)
    {
        static constexpr std::pair<std::string_view, std::string_view> kMap[] = {
            { "R13", "R9" }, { "R12", "R8" }, { "R11", "R7" }, { "R10", "R7" },
            { "R9", "R6" },  { "R8", "R5" },  { "R7", "R4" },  { "R6", "R3" },
            { "R5", "R3" },  { "R4", "R2" },  { "R3", "R2" },  { "R2", "R1" },
        };
        for (const auto& [from, to] : kMap) {
            if (a_code == from) return to;
        }
        return {};
    }

    std::string RankSystem::Badge(const RankDef& a_rank)
    {
        // Symbols count 1..2 within a category; Supreme is fixed. Clamped so malformed ladder
        // data can never build a huge string (the old 13-rank offset formula underflowed here).
        const auto count = [&](int a_base) -> std::size_t {
            const int n = a_rank.level - a_base + 1;
            return static_cast<std::size_t>(n < 1 ? 1 : (n > 2 ? 2 : n));
        };
        switch (a_rank.category) {
        case RankCategory::Enlisted:       return std::string(count(1), '|');
        case RankCategory::Nco:           return std::string(count(3), '^');
        case RankCategory::Officer:       return std::string(count(5), 'o');
        case RankCategory::SeniorOfficer: return std::string(count(7), 'O');
        case RankCategory::Supreme:       return "***";
        }
        return {};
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
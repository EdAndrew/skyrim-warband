#include "domain/Validation.h"

#include <algorithm>
#include <format>
#include <unordered_map>
#include <unordered_set>

namespace SW::Domain
{
    void ValidationReport::Add(Severity a_severity, std::string a_code, std::string a_where, std::string a_message)
    {
        issues.push_back({ a_severity, std::move(a_code), std::move(a_where), std::move(a_message) });
    }

    int ValidationReport::Count(Severity a_severity) const
    {
        return static_cast<int>(std::ranges::count_if(issues, [&](const Issue& a) { return a.severity == a_severity; }));
    }

    bool ValidationReport::Has(std::string_view a_code) const
    {
        return std::ranges::any_of(issues, [&](const Issue& a) { return a.code == a_code; });
    }

    namespace
    {
        // V02: keep the first record of every id.
        template <class T, class Key>
        void DropDuplicates(std::vector<T>& a_items, Key a_key, std::string_view a_what, ValidationReport& a_report)
        {
            std::unordered_set<std::string> seen;
            std::erase_if(a_items, [&](const T& a_item) {
                const std::string key = a_key(a_item);
                if (key.empty()) {
                    a_report.Add(Severity::Error, "V02", std::string(a_what), "record without id dropped");
                    return true;
                }
                if (!seen.insert(key).second) {
                    a_report.Add(Severity::Error, "V02", std::format("{} {}", a_what, key), "duplicate id, later record dropped");
                    return true;
                }
                return false;
            });
        }

        int ResolveLevel(const Roster& a_roster, const std::string& a_code)
        {
            if (a_code.empty()) {
                return 0;
            }
            const auto* rank = a_roster.FindRank(a_code);
            return rank ? rank->level : -1;
        }
    }

    void Validate(Roster& a_roster, ValidationReport& a_report)
    {
        // ---------------------------------------------------------------- V02 duplicates
        DropDuplicates(a_roster.ladder, [](const RankDef& a) { return a.code; }, "rank", a_report);
        DropDuplicates(a_roster.members, [](const Member& a) { return a.id; }, "member", a_report);
        DropDuplicates(a_roster.units, [](const Unit& a) { return a.id; }, "unit", a_report);
        DropDuplicates(a_roster.posts, [](const Post& a) { return a.id; }, "post", a_report);
        a_roster.RebuildIndexes();

        // ---------------------------------------------------------------- V12 ladder levels
        {
            std::unordered_set<int> levels;
            std::erase_if(a_roster.ladder, [&](const RankDef& a) {
                if (a.level < 1 || a.level > 13 || !levels.insert(a.level).second) {
                    a_report.Add(Severity::Error, "V12", "rank " + a.code, std::format("invalid or duplicate level {}", a.level));
                    return true;
                }
                return false;
            });
            std::ranges::sort(a_roster.ladder, {}, &RankDef::level);
            a_roster.RebuildIndexes();
        }

        // ---------------------------------------------------------------- V03 / V04 unit tree
        std::string root;
        for (auto& unit : a_roster.units) {
            if (unit.parent.empty()) {
                if (root.empty()) {
                    root = unit.id;
                } else {
                    a_report.Add(Severity::Error, "V04", "unit " + unit.id, "second root unit, attached to " + root);
                    unit.parent = root;
                }
            } else if (!a_roster.FindUnit(unit.parent)) {
                a_report.Add(Severity::Error, "V03", "unit " + unit.id, "unknown parent '" + unit.parent + "', attached to root");
                unit.parent = root;
            }
        }
        if (root.empty() && !a_roster.units.empty()) {
            a_report.Add(Severity::Error, "V04", "units.json", "no root unit, first unit used as root");
            root = a_roster.units.front().id;
            a_roster.units.front().parent.clear();
        }
        for (auto& unit : a_roster.units) {
            std::unordered_set<std::string> visited{ unit.id };
            std::string                     current = unit.parent;
            while (!current.empty()) {
                if (!visited.insert(current).second) {
                    a_report.Add(Severity::Error, "V04", "unit " + unit.id, "cycle in unit tree, attached to root");
                    unit.parent = unit.id == root ? std::string{} : root;
                    break;
                }
                const auto* parent = a_roster.FindUnit(current);
                current = parent ? parent->parent : std::string{};
            }
        }

        // ---------------------------------------------------------------- posts: V03 unit, V08 range
        std::erase_if(a_roster.posts, [&](const Post& a) {
            if (!a_roster.FindUnit(a.unit)) {
                a_report.Add(Severity::Error, "V03", "post " + a.id, "unknown unit '" + a.unit + "', post dropped");
                return true;
            }
            return false;
        });
        for (auto& post : a_roster.posts) {
            const int min = ResolveLevel(a_roster, post.range.minCode);
            const int max = ResolveLevel(a_roster, post.range.maxCode);
            if (min < 0 || max < 0 || (min > 0 && max > 0 && min > max) || (min == 0) != (max == 0)) {
                a_report.Add(Severity::Error, "V08", "post " + post.id,
                    std::format("invalid rank range [{}, {}], range check disabled", post.range.minCode, post.range.maxCode));
                post.range.min = post.range.max = 0;
            } else {
                post.range.min = min;
                post.range.max = max;
            }
            if (post.slots < 1) {
                a_report.Add(Severity::Warning, "V07", "post " + post.id, "slots < 1, set to 1");
                post.slots = 1;
            }
        }
        a_roster.RebuildIndexes();

        // ---------------------------------------------------------------- assignments: V03, V06, V07
        std::erase_if(a_roster.assignments, [&](const Assignment& a) {
            const auto where = std::format("assignment {} -> {}", a.member, a.post);
            if (!a_roster.FindMember(a.member)) {
                a_report.Add(Severity::Error, "V03", where, "unknown member, dropped");
                return true;
            }
            if (!a_roster.FindPost(a.post)) {
                a_report.Add(Severity::Error, "V03", where, "unknown post, dropped");
                return true;
            }
            return false;
        });
        {
            std::unordered_set<std::string> withPrimary;
            for (auto& a : a_roster.assignments) {
                if (a.mode == AssignmentMode::Concurrent && a.primary) {
                    a.primary = false;
                }
                if (a.primary && !withPrimary.insert(a.member).second) {
                    a_report.Add(Severity::Warning, "V06", "member " + a.member, "more than one primary post; '" + a.post + "' treated as concurrent");
                    a.primary = false;
                    a.mode = AssignmentMode::Concurrent;
                }
            }
            for (const auto& member : a_roster.members) {
                if (member.status == MemberStatus::Active && !withPrimary.contains(member.id)) {
                    a_report.Add(Severity::Info, "V10", "member " + member.id, "active member without a primary post (unassigned)");
                }
            }
            std::unordered_map<std::string, int> holders;
            for (const auto& a : a_roster.assignments) {
                if (a.mode != AssignmentMode::Designate) {
                    ++holders[a.post];
                }
            }
            for (const auto& post : a_roster.posts) {
                if (const auto it = holders.find(post.id); it != holders.end() && it->second > post.slots) {
                    a_report.Add(Severity::Warning, "V07", "post " + post.id, std::format("{} holders for {} slot(s)", it->second, post.slots));
                }
            }
        }

        // ---------------------------------------------------------------- grants: V03, V09
        std::erase_if(a_roster.grants, [&](const RankGrant& a) {
            const auto where = std::format("grant {} -> {}", a.member, a.rank);
            if (!a_roster.FindMember(a.member)) {
                a_report.Add(Severity::Error, "V03", where, "unknown member, dropped");
                return true;
            }
            if (!a_roster.FindRank(a.rank)) {
                a_report.Add(Severity::Error, "V03", where, "unknown rank, dropped");
                return true;
            }
            return false;
        });
        {
            std::unordered_map<std::string, std::size_t> last;
            for (std::size_t i = 0; i < a_roster.grants.size(); ++i) {
                const auto [it, inserted] = last.try_emplace(a_roster.grants[i].member, i);
                if (!inserted) {
                    a_report.Add(Severity::Warning, "V09", "member " + a_roster.grants[i].member, "several rank grants, the last one is used");
                    it->second = i;
                }
            }
            std::vector<RankGrant> kept;
            for (std::size_t i = 0; i < a_roster.grants.size(); ++i) {
                if (last[a_roster.grants[i].member] == i) {
                    kept.push_back(std::move(a_roster.grants[i]));
                }
            }
            a_roster.grants = std::move(kept);
        }

        a_roster.RebuildIndexes();
    }
}

#include "domain/State.h"

#include <algorithm>
#include <unordered_set>

namespace SW::Domain
{
    const MemberState* WarbandState::FindMember(std::string_view a_id) const
    {
        const auto it = std::ranges::find(members, a_id, &MemberState::id);
        return it == members.end() ? nullptr : &*it;
    }

    int WarbandState::IssueOrder(const GameDate& a_date, OrderKind a_kind, std::vector<std::pair<std::string, std::string>> a_args)
    {
        Order order;
        order.number = nextOrder++;
        order.date = a_date;
        order.kind = a_kind;
        order.args = std::move(a_args);
        orders.push_back(std::move(order));
        return orders.back().number;
    }

    namespace
    {
        // Adds one preset member (state, posts, rank) and its history under a_order.
        void AddFromPreset(WarbandState& a_state, const Roster& a_preset, const Member& a_member, const GameDate& a_today, int a_order)
        {
            MemberState ms;
            ms.id = a_member.id;
            ms.status = a_member.status == MemberStatus::Active || a_member.status == MemberStatus::Left ? a_member.status : MemberStatus::NotJoined;
            if (ms.status == MemberStatus::Active) {
                ms.joined = a_today;
            }
            const bool active = ms.status == MemberStatus::Active;
            a_state.members.push_back(std::move(ms));

            for (auto assignment : a_preset.assignments) {
                if (assignment.member != a_member.id || !active) {   // only members in the warband hold posts
                    continue;
                }
                assignment.sinceDays = a_today.days;
                a_state.postHistory.push_back({ a_order, a_today, assignment.member, assignment.post, ChangeKind::Initial });
                a_state.assignments.push_back(std::move(assignment));
            }
            for (auto grant : a_preset.grants) {
                if (grant.member != a_member.id) {
                    continue;
                }
                grant.sinceDays = a_today.days;
                a_state.rankHistory.push_back({ a_order, a_today, grant.member, {}, grant.rank, ChangeKind::Initial });
                a_state.grants.push_back(std::move(grant));
            }
        }
    }

    WarbandState InitialState(const Roster& a_preset, const GameDate& a_today, std::string a_presetId, std::string a_presetVersion)
    {
        WarbandState state;
        state.presetId = std::move(a_presetId);
        state.presetVersion = std::move(a_presetVersion);
        state.units = a_preset.units;
        state.posts = a_preset.posts;
        const int order = state.IssueOrder(a_today, OrderKind::Founding,
            { { "preset", state.presetId }, { "members", std::to_string(a_preset.members.size()) } });
        for (const auto& member : a_preset.members) {
            AddFromPreset(state, a_preset, member, a_today, order);
        }
        return state;
    }

    Roster Compose(const Roster& a_preset, const WarbandState& a_state, ValidationReport& a_report)
    {
        Roster roster;
        roster.units = a_state.units.empty() ? a_preset.units : a_state.units;
        roster.posts = a_state.posts.empty() ? a_preset.posts : a_state.posts;
        roster.ladder = a_preset.ladder;
        roster.members = a_preset.members;
        for (const auto& extra : a_state.extraMembers) {
            roster.members.push_back(extra);
        }
        std::unordered_set<std::string> active;
        for (auto& member : roster.members) {
            const auto* ms = a_state.FindMember(member.id);
            member.status = ms ? ms->status : MemberStatus::NotJoined;
            if (member.status == MemberStatus::Designate || member.status == MemberStatus::Recruiting) {
                member.status = MemberStatus::NotJoined;
            }
            if (member.status == MemberStatus::Active) {
                active.insert(member.id);
            }
        }
        // only members in the warband hold posts (commands keep it so; this guards old or edited data)
        for (const auto& a : a_state.assignments) {
            if (active.contains(a.member)) {
                roster.assignments.push_back(a);
            }
        }
        roster.grants = a_state.grants;

        // Validation re-checks references (a post missing from the structure drops its assignments with a V03 error).
        Validate(roster, a_report);
        return roster;
    }

    std::vector<std::string> NewPresetMembers(const Roster& a_preset, const WarbandState& a_state)
    {
        std::vector<std::string> ids;
        for (const auto& member : a_preset.members) {
            if (!a_state.FindMember(member.id)) {
                ids.push_back(member.id);
            }
        }
        return ids;
    }

    int MergeNewMembers(WarbandState& a_state, const Roster& a_preset, const GameDate& a_today)
    {
        const auto ids = NewPresetMembers(a_preset, a_state);
        if (ids.empty()) {
            return 0;
        }
        std::string list;
        for (const auto& id : ids) {
            list += (list.empty() ? "" : ",") + id;
        }
        const int order = a_state.IssueOrder(a_today, OrderKind::MergePreset, { { "members", list } });
        for (const auto& id : ids) {
            AddFromPreset(a_state, a_preset, *a_preset.FindMember(id), a_today, order);
        }
        return static_cast<int>(ids.size());
    }
}
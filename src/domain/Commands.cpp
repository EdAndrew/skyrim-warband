#include "domain/Commands.h"

#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <type_traits>
#include <unordered_set>

#include "domain/StationCommands.h"

namespace SW::Domain
{
    bool CommandResult::Ok() const
    {
        return std::ranges::none_of(issues, [](const CommandIssue& a) { return a.severity == Severity::Error; });
    }

    bool CommandResult::Has(std::string_view a_key) const
    {
        return std::ranges::any_of(issues, [&](const CommandIssue& a) { return a.key == a_key; });
    }

    namespace
    {
        struct Ctx
        {
            const GameDate& today;
            Roster          roster;  // composed view
            CommandResult&  result;
            const Roster&   preset;  // generic structure (plan base)

            void Error(std::string key, Args args = {}) { result.issues.push_back({ Severity::Error, std::move(key), std::move(args) }); }
            void Warn(std::string key, Args args = {}) { result.issues.push_back({ Severity::Warning, std::move(key), std::move(args) }); }
            void Info(std::string key, Args args = {}) { result.issues.push_back({ Severity::Info, std::move(key), std::move(args) }); }
        };

        MemberStatus StatusOf(const WarbandState& s, std::string_view m)
        {
            const auto* ms = s.FindMember(m);
            return ms ? ms->status : MemberStatus::NotJoined;
        }

        const Assignment* PostOf(const WarbandState& s, std::string_view m)
        {
            const auto it = std::ranges::find(s.assignments, m, &Assignment::member);
            return it == s.assignments.end() ? nullptr : &*it;
        }

        const RankGrant* GrantOf(const WarbandState& s, std::string_view m)
        {
            const auto it = std::ranges::find(s.grants, m, &RankGrant::member);
            return it == s.grants.end() ? nullptr : &*it;
        }

        const Member* Find(Ctx& c, std::string_view m)
        {
            const auto* member = c.roster.FindMember(std::string(m));
            if (!member) {
                c.Error("cmd.err.unknownMember", { { "member", std::string(m) } });
            }
            return member;
        }

        Member* ExtraOf(WarbandState& s, std::string_view id)
        {
            const auto it = std::ranges::find(s.extraMembers, id, &Member::id);
            return it == s.extraMembers.end() ? nullptr : &*it;
        }

        MemberState& StateOf(WarbandState& s, const std::string& id)
        {
            auto it = std::ranges::find(s.members, id, &MemberState::id);
            if (it == s.members.end()) {
                s.members.push_back({ id });
                return s.members.back();
            }
            return *it;
        }

        void Run(Ctx& c, WarbandState& s, const AssignCmd& cmd, bool apply)
        {
            if (!Find(c, cmd.member)) return;
            const auto* post = c.roster.FindPost(cmd.post);
            if (!post) {
                c.Error("cmd.err.unknownPost", { { "post", cmd.post } });
                return;
            }
            if (StatusOf(s, cmd.member) == MemberStatus::Left) {
                c.Error("cmd.err.memberLeft", { { "member", cmd.member } });
                return;
            }
            if (StatusOf(s, cmd.member) != MemberStatus::Active) {
                c.Error("cmd.err.notJoined", { { "member", cmd.member } });   // members hold posts only after joining
                return;
            }
            const auto* current = PostOf(s, cmd.member);
            if (current && current->post == cmd.post) {
                c.Error("cmd.err.alreadyHolds", { { "member", cmd.member }, { "post", cmd.post } });
                return;
            }
            // a full post: its earliest holder becomes unassigned
            std::string displaced;
            if (std::ranges::count(s.assignments, cmd.post, &Assignment::post) >= post->slots) {
                displaced = std::ranges::find(s.assignments, cmd.post, &Assignment::post)->member;
                const auto* d = c.roster.FindMember(displaced);
                if (d && d->isPlayer) {
                    c.Error("cmd.err.commanderSeat");
                    return;
                }
                c.Info("cmd.info.displaces", { { "member", displaced } });
            }
            c.result.kind = current ? OrderKind::Transfer : OrderKind::Appoint;
            c.result.args = { { "member", cmd.member }, { "post", cmd.post } };
            if (current) {
                c.result.args.emplace_back("fromPost", current->post);
            }
            if (!displaced.empty()) {
                c.result.args.emplace_back("displaced", displaced);
            }
            if (!apply) return;

            const int order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            if (current) {
                const std::string old = current->post;
                std::erase_if(s.assignments, [&](const Assignment& a) { return a.member == cmd.member; });
                s.postHistory.push_back({ order, c.today, cmd.member, old, ChangeKind::Dismissed });
            }
            if (!displaced.empty()) {
                std::erase_if(s.assignments, [&](const Assignment& a) { return a.member == displaced; });
                s.postHistory.push_back({ order, c.today, displaced, cmd.post, ChangeKind::Dismissed });
            }
            Assignment a;
            a.member = cmd.member;
            a.post = cmd.post;
            a.sinceDays = c.today.days;
            s.assignments.push_back(a);
            s.postHistory.push_back({ order, c.today, cmd.member, cmd.post, current ? ChangeKind::Transferred : ChangeKind::Appointed });
        }

        void Run(Ctx& c, WarbandState& s, const UnassignCmd& cmd, bool apply)
        {
            const auto* member = Find(c, cmd.member);
            if (!member) return;
            if (member->isPlayer) {
                c.Error("cmd.err.commander");
                return;
            }
            const auto* current = PostOf(s, cmd.member);
            if (!current) {
                c.Error("cmd.err.noPost", { { "member", cmd.member } });
                return;
            }
            c.result.kind = OrderKind::Dismiss;
            c.result.args = { { "member", cmd.member }, { "post", current->post } };
            if (!apply) return;
            const std::string post = current->post;
            const int         order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            std::erase_if(s.assignments, [&](const Assignment& a) { return a.member == cmd.member; });
            s.postHistory.push_back({ order, c.today, cmd.member, post, ChangeKind::Dismissed });
        }

        void Run(Ctx& c, WarbandState& s, const SetRankCmd& cmd, bool apply)
        {
            const auto* member = Find(c, cmd.member);
            if (!member) return;
            const auto* old = GrantOf(s, cmd.member);
            const auto* from = old ? c.roster.FindRank(old->rank) : nullptr;
            const auto* to = cmd.rank.empty() ? nullptr : c.roster.FindRank(cmd.rank);
            if (!cmd.rank.empty() && !to) {
                c.Error("cmd.err.unknownRank", { { "rank", cmd.rank } });
                return;
            }
            if ((old ? old->rank : std::string{}) == cmd.rank) {
                c.Error("cmd.err.sameRank");
                return;
            }
            if (to && to->category == RankCategory::Supreme && !member->isPlayer) {
                c.Error("cmd.err.supremeOnly");
                return;
            }
            if (!to) {
                c.result.kind = OrderKind::RevokeRank;
            } else if (!from) {
                c.result.kind = OrderKind::GrantRank;
            } else {
                c.result.kind = to->level > from->level ? OrderKind::Promote : OrderKind::Demote;
            }
            c.result.args = { { "member", cmd.member } };
            if (old) c.result.args.emplace_back("fromRank", old->rank);
            if (to) c.result.args.emplace_back("rank", cmd.rank);
            if (!apply) return;

            const int order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            const std::string fromCode = old ? old->rank : std::string{};
            std::erase_if(s.grants, [&](const RankGrant& g) { return g.member == cmd.member; });
            if (to) {
                RankGrant g;
                g.member = cmd.member;
                g.rank = cmd.rank;
                g.sinceDays = c.today.days;
                s.grants.push_back(g);
            }
            const auto change = c.result.kind == OrderKind::Promote ? ChangeKind::Promoted : c.result.kind == OrderKind::Demote ? ChangeKind::Demoted :
                                c.result.kind == OrderKind::RevokeRank ? ChangeKind::Revoked : ChangeKind::Granted;
            s.rankHistory.push_back({ order, c.today, cmd.member, fromCode, cmd.rank, change });
        }

        void Run(Ctx& c, WarbandState& s, const EnlistCmd& cmd, bool apply)
        {
            std::string id = cmd.member;
            std::string planned;
            if (cmd.newMember) {
                id = cmd.newMember->id;
                if (id.empty() || c.roster.FindMember(id)) {
                    c.Error("cmd.err.idTaken", { { "member", id } });
                    return;
                }
                planned = cmd.newMember->plannedPost;
            } else {
                const auto* member = Find(c, id);
                if (!member) return;
                if (StatusOf(s, id) == MemberStatus::Active) {
                    c.Error("cmd.err.alreadyActive", { { "member", id } });
                    return;
                }
                planned = member->plannedPost;
            }
            // planned post: taken up when vacant, otherwise she joins unassigned
            std::string takes;
            if (!planned.empty()) {
                if (const auto* post = c.roster.FindPost(planned)) {
                    if (std::ranges::count(c.roster.assignments, planned, &Assignment::post) < post->slots) {
                        takes = planned;
                        c.Info("cmd.info.takesUpPost", { { "post", planned } });
                    } else {
                        c.Info("cmd.info.plannedPostTaken", { { "post", planned } });
                    }
                }
            }
            c.result.kind = OrderKind::Enlist;
            c.result.args = { { "member", id } };
            if (cmd.newMember) {
                c.result.args.emplace_back("name", cmd.newMember->name);   // shown while the member is not in the roster yet
            }
            if (!takes.empty()) {
                c.result.args.emplace_back("post", takes);
            }
            if (!cmd.source.empty()) {
                c.result.args.emplace_back("source", cmd.source);   // the order text says how she came in
            }
            if (!apply) return;
            const int order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            if (cmd.newMember) {
                auto m = *cmd.newMember;
                m.status = MemberStatus::Active;
                m.plannedPost.clear();
                s.extraMembers.push_back(std::move(m));
            } else if (auto* extra = ExtraOf(s, id)) {
                extra->plannedPost.clear();   // the plan is fulfilled (or overtaken); a later re-enlistment starts unassigned
            }
            auto& ms = StateOf(s, id);
            ms.status = MemberStatus::Active;
            ms.joined = c.today;
            ms.left.reset();
            if (!takes.empty()) {
                std::erase_if(s.assignments, [&](const Assignment& a) { return a.member == id; });
                Assignment a;
                a.member = id;
                a.post = takes;
                a.sinceDays = c.today.days;
                s.assignments.push_back(a);
                s.postHistory.push_back({ order, c.today, id, takes, ChangeKind::Appointed });
            }
        }

        // ------------------------------------------------------------ plan import (docs/12 section 11.3)
        bool SharesForm(const Member& a, const Member& b)
        {
            for (const auto& fa : a.forms) {
                for (const auto& fb : b.forms) {
                    std::string pa = fa.plugin, pb = fb.plugin;
                    std::ranges::transform(pa, pa.begin(), [](unsigned char x) { return static_cast<char>(std::tolower(x)); });
                    std::ranges::transform(pb, pb.begin(), [](unsigned char x) { return static_cast<char>(std::tolower(x)); });
                    if (pa == pb && fa.localId == fb.localId) {
                        return true;
                    }
                }
            }
            return false;
        }

        std::string JoinIds(const std::vector<std::string>& a_ids)
        {
            std::string out;
            for (const auto& id : a_ids) {
                out += (out.empty() ? "" : ",") + id;
            }
            return out;
        }

        void Run(Ctx& c, WarbandState& s, const ImportPlanCmd& cmd, bool apply)
        {
            const auto& plan = cmd.plan;
            if (!plan.hasStructure && !plan.hasStaffing) {
                c.Error("cmd.err.planEmpty");
                return;
            }

            // ---------------------------------------------------------------- structure
            Structure structure;
            if (plan.hasStructure) {
                structure = BuildStructure(plan, c.preset.units, c.preset.posts);
                for (const auto& issue : structure.issues) {
                    c.Warn(issue.key, { { "id", issue.id } });
                }
                if (structure.units.empty()) {
                    c.Error("cmd.err.planNoUnits");
                    return;
                }
            } else {
                structure.units = c.roster.units;
                structure.posts = c.roster.posts;
            }
            const auto findPost = [&](const std::string& a_id) -> const Post* {
                const auto it = std::ranges::find(structure.posts, a_id, &Post::id);
                return it == structure.posts.end() ? nullptr : &*it;
            };

            // active members whose post disappears (or no longer has a slot for them) become unassigned
            std::vector<std::string> unassigned;
            {
                std::unordered_map<std::string, int> held;
                for (const auto& a : c.roster.assignments) {
                    const auto* post = findPost(a.post);
                    if (!post || ++held[a.post] > post->slots) {
                        unassigned.push_back(a.member);
                        c.Info("cmd.info.planUnassigned", { { "member", a.member }, { "post", a.post } });
                    }
                }
            }

            // ---------------------------------------------------------------- staffing
            struct Planned
            {
                const PlanMember* source;
                bool              exists;   // already in the roster (not joined): updated
            };
            std::vector<Planned>            planned;
            std::unordered_set<std::string> seen;
            for (const auto& pm : plan.members) {
                const auto& id = pm.member.id;
                if (id.empty() || !seen.insert(id).second) {
                    continue;
                }
                const auto* existing = c.roster.FindMember(id);
                const auto  status = StatusOf(s, id);
                if (existing && (status == MemberStatus::Active || status == MemberStatus::Left || existing->isPlayer)) {
                    c.Info("cmd.info.planKeeps", { { "member", id } });
                    continue;
                }
                const auto other = std::ranges::find_if(c.roster.members, [&](const Member& m) { return m.id != id && SharesForm(m, pm.member); });
                if (other != c.roster.members.end()) {
                    c.Warn("cmd.warn.planFormTaken", { { "name", pm.member.name }, { "member", other->id } });
                    continue;
                }
                if (!pm.member.plannedPost.empty() && !findPost(pm.member.plannedPost)) {
                    c.Warn("cmd.warn.planUnknownPlannedPost", { { "name", pm.member.name }, { "id", pm.member.plannedPost } });
                }
                if (!pm.rank.empty()) {
                    const auto* rank = c.roster.FindRank(pm.rank);
                    if (!rank || rank->category == RankCategory::Supreme) {
                        c.Warn("cmd.warn.planUnknownRank", { { "name", pm.member.name }, { "id", pm.rank } });
                    }
                }
                planned.push_back({ &pm, existing != nullptr });
            }

            c.result.kind = OrderKind::ImportPlan;
            c.result.args = { { "plan", plan.name.empty() ? plan.id : plan.name }, { "planZh", plan.nameZh }, { "structure", std::to_string(structure.changes) },
                { "members", std::to_string(planned.size()) } };
            if (!unassigned.empty()) {
                c.result.args.emplace_back("unassigned", JoinIds(unassigned));
            }
            if (!apply) return;

            const int order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            if (plan.hasStructure) {
                s.units = structure.units;
                s.posts = structure.posts;
            }
            for (const auto& id : unassigned) {
                if (const auto* a = PostOf(s, id)) {
                    s.postHistory.push_back({ order, c.today, id, a->post, ChangeKind::Dismissed });
                }
                std::erase_if(s.assignments, [&](const Assignment& a) { return a.member == id; });
            }
            // planned posts that no longer exist
            for (auto& m : s.extraMembers) {
                if (!m.plannedPost.empty() && !findPost(m.plannedPost)) {
                    m.plannedPost.clear();
                }
            }
            for (const auto& p : planned) {
                auto m = p.source->member;
                m.status = MemberStatus::NotJoined;
                if (!m.plannedPost.empty() && !findPost(m.plannedPost)) {
                    m.plannedPost.clear();
                }
                if (auto* extra = ExtraOf(s, m.id)) {
                    *extra = std::move(m);
                } else if (!c.preset.FindMember(m.id)) {
                    s.extraMembers.push_back(std::move(m));
                }
                const auto& id = p.source->member.id;
                StateOf(s, id).status = MemberStatus::NotJoined;
                std::erase_if(s.assignments, [&](const Assignment& a) { return a.member == id; });

                const auto& code = p.source->rank;
                const auto* rank = code.empty() ? nullptr : c.roster.FindRank(code);
                if (!rank || rank->category == RankCategory::Supreme) {
                    continue;
                }
                const auto* old = GrantOf(s, id);
                if (old && old->rank == code) {
                    continue;
                }
                const std::string from = old ? old->rank : std::string{};
                std::erase_if(s.grants, [&](const RankGrant& g) { return g.member == id; });
                RankGrant g;
                g.member = id;
                g.rank = code;
                g.sinceDays = c.today.days;
                s.grants.push_back(g);
                s.rankHistory.push_back({ order, c.today, id, from, code, ChangeKind::Granted });
            }
        }

        void Run(Ctx& c, WarbandState& s, const DischargeCmd& cmd, bool apply)
        {
            const auto* member = Find(c, cmd.member);
            if (!member) return;
            if (member->isPlayer) {
                c.Error("cmd.err.commander");
                return;
            }
            if (StatusOf(s, cmd.member) == MemberStatus::Left) {
                c.Error("cmd.err.memberLeft", { { "member", cmd.member } });
                return;
            }
            if (PostOf(s, cmd.member)) {
                c.Info("cmd.info.postVacated");
            }
            c.result.kind = OrderKind::Discharge;
            c.result.args = { { "member", cmd.member } };
            if (!apply) return;
            const int order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            if (const auto* p = PostOf(s, cmd.member)) {
                s.postHistory.push_back({ order, c.today, cmd.member, p->post, ChangeKind::Dismissed });
            }
            std::erase_if(s.assignments, [&](const Assignment& a) { return a.member == cmd.member; });
            auto& ms = StateOf(s, cmd.member);
            ms.status = MemberStatus::Left;
            ms.left = c.today;
        }

        // v0.25 station commands: handled in Stations.cpp
        template <class T>
        concept StationCommand = std::is_same_v<T, CreateStationCmd> || std::is_same_v<T, MoveStationCmd> || std::is_same_v<T, RenameStationCmd> ||
                                 std::is_same_v<T, RemoveStationCmd> || std::is_same_v<T, SetUnitStationCmd> || std::is_same_v<T, SetMemberStationCmd>;

        template <StationCommand T>
        void Run(Ctx& c, WarbandState& s, const T& cmd, bool apply)
        {
            StationCommands::Run(c.roster, s, c.today, cmd, apply, c.result);
        }

        CommandResult Dispatch(WarbandState& a_state, const Roster& a_preset, const Command& a_command, const GameDate& a_today, bool a_apply)
        {
            CommandResult    result;
            ValidationReport report;
            Ctx              c{ a_today, Compose(a_preset, a_state, report), result, a_preset };
            result.orderNumber = a_state.nextOrder;
            std::visit([&](const auto& cmd) { Run(c, a_state, cmd, a_apply); }, a_command);
            return result;
        }
    }

    CommandResult Check(const WarbandState& a_state, const Roster& a_preset, const Command& a_command, const GameDate& a_today)
    {
        auto copy = a_state;
        return Dispatch(copy, a_preset, a_command, a_today, false);
    }

    CommandResult Execute(WarbandState& a_state, const Roster& a_preset, const Command& a_command, const GameDate& a_today)
    {
        return Dispatch(a_state, a_preset, a_command, a_today, true);
    }
}
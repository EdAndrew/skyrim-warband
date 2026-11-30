#include "domain/Commands.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "domain/Names.h"
#include "domain/PostSystem.h"
#include "domain/RankSystem.h"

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
            const Roster&         preset;
            const PromotionRules& rules;
            const GameDate&       today;
            Roster                roster;   // composed view for validation
            CommandResult&        result;

            void Error(std::string key, Args args = {}) { result.issues.push_back({ Severity::Error, std::move(key), std::move(args) }); }
            void Warn(std::string key, Args args = {}) { result.issues.push_back({ Severity::Warning, std::move(key), std::move(args) }); }
            void Info(std::string key, Args args = {}) { result.issues.push_back({ Severity::Info, std::move(key), std::move(args) }); }
        };

        std::string ModeName(AssignmentMode m) { return std::string(Names::ToName(m)); }

        MemberStatus StatusOf(const WarbandState& a_state, std::string_view a_member)
        {
            const auto* ms = a_state.FindMember(a_member);
            return ms ? ms->status : MemberStatus::NotJoined;
        }

        const Assignment* Held(const WarbandState& a_state, std::string_view a_member, std::string_view a_post)
        {
            const auto it = std::ranges::find_if(a_state.assignments, [&](const Assignment& a) { return a.member == a_member && a.post == a_post; });
            return it == a_state.assignments.end() ? nullptr : &*it;
        }

        const Assignment* PrimaryOf(const WarbandState& a_state, std::string_view a_member)
        {
            const auto it = std::ranges::find_if(a_state.assignments, [&](const Assignment& a) { return a.member == a_member && a.primary; });
            return it == a_state.assignments.end() ? nullptr : &*it;
        }

        const RankGrant* GrantOf(const WarbandState& a_state, std::string_view a_member)
        {
            const auto it = std::ranges::find(a_state.grants, a_member, &RankGrant::member);
            return it == a_state.grants.end() ? nullptr : &*it;
        }

        // Rank fit of a (possibly hypothetical) post for a member, using a rank level override when given.
        void FitWarnings(Ctx& c, std::string_view a_member, std::string_view a_post, std::optional<int> a_level, bool a_transferHint)
        {
            const auto* post = c.roster.FindPost(std::string(a_post));
            if (!post || post->range.Empty()) {
                return;
            }
            if (!a_level) {
                c.Warn("cmd.warn.unranked", { { "member", std::string(a_member) } });
                return;
            }
            if (*a_level < post->range.min) {
                c.Warn("cmd.warn.underRanked", { { "member", std::string(a_member) }, { "post", std::string(a_post) } });
            } else if (*a_level > post->range.max) {
                c.Warn(a_transferHint ? "cmd.warn.considerTransfer" : "cmd.warn.overRanked", { { "member", std::string(a_member) }, { "post", std::string(a_post) } });
            }
        }

        std::optional<int> LevelOf(const Ctx& c, const WarbandState& a_state, std::string_view a_member)
        {
            const auto* g = GrantOf(a_state, a_member);
            const auto* r = g ? c.roster.FindRank(g->rank) : nullptr;
            return r ? std::optional<int>(r->level) : std::nullopt;
        }

        bool MemberExists(Ctx& c, std::string_view a_member)
        {
            if (!c.roster.FindMember(std::string(a_member))) {
                c.Error("cmd.err.unknownMember", { { "member", std::string(a_member) } });
                return false;
            }
            return true;
        }

        // ------------------------------------------------------------ handlers: check (and apply when a_state is writable)
        void Run(Ctx& c, WarbandState& s, const AppointCmd& cmd, bool apply)
        {
            if (!MemberExists(c, cmd.member)) return;
            const auto* post = c.roster.FindPost(cmd.post);
            if (!post) {
                c.Error("cmd.err.unknownPost", { { "post", cmd.post } });
                return;
            }
            const auto status = StatusOf(s, cmd.member);
            const bool primary = cmd.mode != AssignmentMode::Concurrent;
            if (status == MemberStatus::Left) {
                c.Error("cmd.err.memberLeft", { { "member", cmd.member } });
            } else if (cmd.mode != AssignmentMode::Designate && status != MemberStatus::Active) {
                c.Error("cmd.err.notActive", { { "member", cmd.member } });
            }
            if (Held(s, cmd.member, cmd.post)) {
                c.Error("cmd.err.alreadyHolds", { { "member", cmd.member }, { "post", cmd.post } });
            }
            if (cmd.mode != AssignmentMode::Designate) {
                const auto holders = std::ranges::count_if(s.assignments, [&](const Assignment& a) {
                    return a.post == cmd.post && a.member != cmd.member && a.mode != AssignmentMode::Designate;
                });
                if (holders >= post->slots) {
                    if (cmd.mode == AssignmentMode::Concurrent) {
                        c.Warn("cmd.warn.postFull", { { "post", cmd.post } });
                    } else {
                        c.Error("cmd.err.postFull", { { "post", cmd.post } });
                    }
                }
                FitWarnings(c, cmd.member, cmd.post, LevelOf(c, s, cmd.member), false);
            }
            const auto* old = primary ? PrimaryOf(s, cmd.member) : nullptr;
            c.result.kind = old ? OrderKind::Transfer : OrderKind::Appoint;
            c.result.args = { { "member", cmd.member }, { "post", cmd.post }, { "mode", ModeName(cmd.mode) } };
            if (old) {
                c.result.args.emplace_back("fromPost", old->post);
                c.Info("cmd.info.replacesPrimary", { { "post", old->post } });
            }
            if (!apply || !c.result.Ok()) return;

            const int  order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            if (old) {
                const std::string oldPost = old->post;
                std::erase_if(s.assignments, [&](const Assignment& a) { return a.member == cmd.member && a.post == oldPost; });
                s.postHistory.push_back({ order, c.today, cmd.member, oldPost, AssignmentMode::Formal, ChangeKind::Dismissed });
            }
            Assignment a;
            a.member = cmd.member;
            a.post = cmd.post;
            a.mode = cmd.mode;
            a.primary = primary;
            a.sinceDays = c.today.days;
            s.assignments.push_back(a);
            s.postHistory.push_back({ order, c.today, cmd.member, cmd.post, cmd.mode, old ? ChangeKind::Transferred : ChangeKind::Appointed });
        }

        void Run(Ctx& c, WarbandState& s, const DismissCmd& cmd, bool apply)
        {
            if (!MemberExists(c, cmd.member)) return;
            const auto* held = Held(s, cmd.member, cmd.post);
            if (!held) {
                c.Error("cmd.err.notHolding", { { "member", cmd.member }, { "post", cmd.post } });
                return;
            }
            if (held->primary && std::ranges::count_if(s.assignments, [&](const Assignment& a) { return a.member == cmd.member; }) == 1) {
                c.Info("cmd.info.becomesUnassigned", { { "member", cmd.member } });
            }
            const auto mode = held->mode;
            c.result.kind = OrderKind::Dismiss;
            c.result.args = { { "member", cmd.member }, { "post", cmd.post } };
            if (!apply || !c.result.Ok()) return;
            const int order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            std::erase_if(s.assignments, [&](const Assignment& a) { return a.member == cmd.member && a.post == cmd.post; });
            s.postHistory.push_back({ order, c.today, cmd.member, cmd.post, mode, ChangeKind::Dismissed });
        }

        void Run(Ctx& c, WarbandState& s, const SetModeCmd& cmd, bool apply)
        {
            if (!MemberExists(c, cmd.member)) return;
            const auto* held = Held(s, cmd.member, cmd.post);
            if (!held) {
                c.Error("cmd.err.notHolding", { { "member", cmd.member }, { "post", cmd.post } });
                return;
            }
            if (held->mode == cmd.mode) {
                c.Error("cmd.err.sameMode");
            } else if (held->primary && cmd.mode == AssignmentMode::Concurrent) {
                c.Error("cmd.err.primaryNotConcurrent");
            } else if (!held->primary && cmd.mode != AssignmentMode::Concurrent) {
                c.Error("cmd.err.secondaryMustBeConcurrent");
            }
            if ((cmd.mode == AssignmentMode::Formal || cmd.mode == AssignmentMode::Acting) && StatusOf(s, cmd.member) != MemberStatus::Active) {
                c.Error("cmd.err.notActive", { { "member", cmd.member } });
            }
            if (cmd.mode == AssignmentMode::Formal) {
                FitWarnings(c, cmd.member, cmd.post, LevelOf(c, s, cmd.member), false);
            }
            c.result.kind = OrderKind::SetMode;
            c.result.args = { { "member", cmd.member }, { "post", cmd.post }, { "mode", ModeName(cmd.mode) }, { "fromMode", ModeName(held->mode) } };
            if (!apply || !c.result.Ok()) return;
            const int order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            for (auto& a : s.assignments) {
                if (a.member == cmd.member && a.post == cmd.post) {
                    a.mode = cmd.mode;
                    a.sinceDays = c.today.days;
                }
            }
            s.postHistory.push_back({ order, c.today, cmd.member, cmd.post, cmd.mode, ChangeKind::ModeChanged });
        }

        void Run(Ctx& c, WarbandState& s, const EnlistCmd& cmd, bool apply)
        {
            if (cmd.newMember) {
                if (cmd.newMember->id.empty() || c.roster.FindMember(cmd.newMember->id)) {
                    c.Error("cmd.err.idTaken", { { "member", cmd.newMember->id } });
                    return;
                }
            } else {
                if (!MemberExists(c, cmd.member)) return;
                if (StatusOf(s, cmd.member) == MemberStatus::Active) {
                    c.Error("cmd.err.alreadyActive", { { "member", cmd.member } });
                    return;
                }
            }
            const std::string id = cmd.newMember ? cmd.newMember->id : cmd.member;
            const auto        designated = std::ranges::count_if(s.assignments, [&](const Assignment& a) { return a.member == id && a.mode == AssignmentMode::Designate; });
            if (cmd.confirmDesignated && designated > 0) {
                c.Info("cmd.info.designatedConfirmed", { { "member", id } });
            }
            c.result.kind = OrderKind::Enlist;
            c.result.args = { { "member", id } };
            if (!apply || !c.result.Ok()) return;
            const int order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            if (cmd.newMember) {
                auto m = *cmd.newMember;
                m.status = MemberStatus::Active;
                s.extraMembers.push_back(std::move(m));
            }
            auto it = std::ranges::find(s.members, id, &MemberState::id);
            if (it == s.members.end()) {
                s.members.push_back({ id });
                it = std::prev(s.members.end());
            }
            it->status = MemberStatus::Active;
            it->joined = c.today;
            it->left.reset();
            if (cmd.confirmDesignated) {
                for (auto& a : s.assignments) {
                    if (a.member == id && a.mode == AssignmentMode::Designate) {
                        a.mode = AssignmentMode::Formal;
                        a.sinceDays = c.today.days;
                        s.postHistory.push_back({ order, c.today, id, a.post, AssignmentMode::Formal, ChangeKind::ModeChanged });
                    }
                }
            }
        }

        void Run(Ctx& c, WarbandState& s, const DischargeCmd& cmd, bool apply)
        {
            if (!MemberExists(c, cmd.member)) return;
            if (c.roster.FindMember(cmd.member)->isPlayer) {
                c.Error("cmd.err.commander");
                return;
            }
            if (StatusOf(s, cmd.member) == MemberStatus::Left) {
                c.Error("cmd.err.memberLeft", { { "member", cmd.member } });
                return;
            }
            const auto posts = std::ranges::count_if(s.assignments, [&](const Assignment& a) { return a.member == cmd.member; });
            if (posts > 0) {
                c.Info("cmd.info.postsVacated", { { "count", std::to_string(posts) } });
            }
            c.result.kind = OrderKind::Discharge;
            c.result.args = { { "member", cmd.member } };
            if (!apply || !c.result.Ok()) return;
            const int order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            for (const auto& a : s.assignments) {
                if (a.member == cmd.member) {
                    s.postHistory.push_back({ order, c.today, cmd.member, a.post, a.mode, ChangeKind::Dismissed });
                }
            }
            std::erase_if(s.assignments, [&](const Assignment& a) { return a.member == cmd.member; });
            auto it = std::ranges::find(s.members, cmd.member, &MemberState::id);
            if (it == s.members.end()) {
                s.members.push_back({ cmd.member });
                it = std::prev(s.members.end());
            }
            it->status = MemberStatus::Left;
            it->left = c.today;
        }

        void Run(Ctx& c, WarbandState& s, const GrantRankCmd& cmd, bool apply)
        {
            if (!MemberExists(c, cmd.member)) return;
            const auto* rank = c.roster.FindRank(cmd.rank);
            if (!rank) {
                c.Error("cmd.err.unknownRank", { { "rank", cmd.rank } });
                return;
            }
            const auto* top = c.roster.FindRank(c.rules.maxByCommand);
            if (top && rank->level > top->level) {
                c.Error("cmd.err.aboveMax", { { "rank", cmd.rank } });
            }
            if (StatusOf(s, cmd.member) == MemberStatus::Left) {
                c.Error("cmd.err.memberLeft", { { "member", cmd.member } });
            }
            const auto* old = GrantOf(s, cmd.member);
            if (old && old->rank == cmd.rank && old->type == cmd.type) {
                c.Error("cmd.err.sameRank");
            } else if (old && old->type == RankType::Regular) {
                // A regular rank only changes through promotion (RNK-03); demotion arrives in v0.4 (RNK-04).
                c.Error("cmd.err.hasRankUsePromote", { { "member", cmd.member } });
            }
            if (cmd.type != RankType::Honorary) {
                if (const auto* primary = PrimaryOf(s, cmd.member)) {
                    FitWarnings(c, cmd.member, primary->post, rank->level, true);
                }
            }
            c.result.kind = OrderKind::GrantRank;
            c.result.args = { { "member", cmd.member }, { "rank", cmd.rank }, { "type", std::string(Names::ToName(cmd.type)) } };
            if (old) {
                c.result.args.emplace_back("fromRank", old->rank);
            }
            if (!apply || !c.result.Ok()) return;
            const int order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            const std::string from = old ? old->rank : std::string{};
            std::erase_if(s.grants, [&](const RankGrant& g) { return g.member == cmd.member; });
            RankGrant g;
            g.member = cmd.member;
            g.rank = cmd.rank;
            g.type = cmd.type;
            g.sinceDays = c.today.days;
            s.grants.push_back(g);
            s.rankHistory.push_back({ order, c.today, cmd.member, from, cmd.rank, cmd.type, ChangeKind::Granted });
        }

        void Run(Ctx& c, WarbandState& s, const PromoteCmd& cmd, bool apply)
        {
            if (!MemberExists(c, cmd.member)) return;
            const auto* grant = GrantOf(s, cmd.member);
            if (!grant) {
                c.Error("cmd.err.noRankYet", { { "member", cmd.member } });
                return;
            }
            if (grant->type == RankType::Honorary) {
                c.Error("cmd.err.honorary");
                return;
            }
            const auto* current = c.roster.FindRank(grant->rank);
            const auto* target = c.roster.FindRank(cmd.rank);
            const auto* top = c.roster.FindRank(c.rules.maxByCommand);
            if (!current || !target) {
                c.Error("cmd.err.unknownRank", { { "rank", cmd.rank } });
                return;
            }
            if (target->level <= current->level) {
                c.Error("cmd.err.notHigher");
            } else if (top && target->level > top->level) {
                c.Error("cmd.err.aboveMax", { { "rank", cmd.rank } });
            } else if (!cmd.special) {
                if (target->level != current->level + 1) {
                    c.Error("cmd.err.skipNeedsSpecial");
                }
                const auto it = c.rules.minDaysInRank.find(current->code);
                const int  minDays = it == c.rules.minDaysInRank.end() ? 0 : it->second;
                const int  days = grant->sinceDays < 0 ? -1 : static_cast<int>(std::floor(c.today.days - grant->sinceDays));
                if (days < minDays) {
                    c.Error("cmd.err.notEligible", { { "days", std::to_string(std::max(days, 0)) }, { "min", std::to_string(minDays) } });
                }
            }
            if (StatusOf(s, cmd.member) != MemberStatus::Active) {
                c.Error("cmd.err.notActive", { { "member", cmd.member } });
            }
            if (const auto* primary = PrimaryOf(s, cmd.member)) {
                FitWarnings(c, cmd.member, primary->post, target->level, true);
            }
            c.result.kind = OrderKind::Promote;
            c.result.args = { { "member", cmd.member }, { "fromRank", grant->rank }, { "rank", cmd.rank } };
            if (cmd.special) {
                c.result.args.emplace_back("special", "1");
            }
            if (!apply || !c.result.Ok()) return;
            const int order = s.IssueOrder(c.today, c.result.kind, c.result.args);
            c.result.orderNumber = order;
            const std::string from = grant->rank;
            const auto        type = grant->type;
            for (auto& g : s.grants) {
                if (g.member == cmd.member) {
                    g.rank = cmd.rank;
                    g.sinceDays = c.today.days;
                    g.since.clear();
                }
            }
            s.rankHistory.push_back({ order, c.today, cmd.member, from, cmd.rank, type, ChangeKind::Promoted });
        }

        CommandResult Dispatch(WarbandState& a_state, const Roster& a_preset, const PromotionRules& a_rules, const Command& a_command, const GameDate& a_today, bool a_apply)
        {
            CommandResult    result;
            ValidationReport report;
            Ctx              c{ a_preset, a_rules, a_today, Compose(a_preset, a_state, report), result };
            result.orderNumber = a_state.nextOrder;
            std::visit([&](const auto& cmd) { Run(c, a_state, cmd, a_apply); }, a_command);
            return result;
        }
    }

    CommandResult Check(const WarbandState& a_state, const Roster& a_preset, const PromotionRules& a_rules, const Command& a_command, const GameDate& a_today)
    {
        auto copy = a_state;
        return Dispatch(copy, a_preset, a_rules, a_command, a_today, false);
    }

    CommandResult Execute(WarbandState& a_state, const Roster& a_preset, const PromotionRules& a_rules, const Command& a_command, const GameDate& a_today)
    {
        return Dispatch(a_state, a_preset, a_rules, a_command, a_today, true);
    }

    std::optional<PromotionStatus> Promotion(const Roster& a_roster, const PromotionRules& a_rules, std::string_view a_member, const GameDate& a_today)
    {
        const auto it = std::ranges::find(a_roster.grants, a_member, &RankGrant::member);
        if (it == a_roster.grants.end() || it->type == RankType::Honorary) {
            return std::nullopt;
        }
        const auto* member = a_roster.FindMember(std::string(a_member));
        const auto* current = a_roster.FindRank(it->rank);
        if (!member || !current || member->isPlayer) {
            return std::nullopt;
        }
        PromotionStatus p;
        p.current = current->code;
        p.days = it->sinceDays < 0 ? -1 : static_cast<int>(std::floor(a_today.days - it->sinceDays));
        const auto min = a_rules.minDaysInRank.find(current->code);
        p.minDays = min == a_rules.minDaysInRank.end() ? 0 : min->second;
        const auto* top = a_roster.FindRank(a_rules.maxByCommand);
        for (const auto& r : a_roster.ladder) {
            if (r.level == current->level + 1 && (!top || r.level <= top->level)) {
                p.next = r.code;
            }
        }
        p.eligible = !p.next.empty() && p.days >= p.minDays && member->status == MemberStatus::Active;
        return p;
    }

    std::vector<TemplateGap> SquadGaps(const Roster& a_roster, std::string_view a_unit)
    {
        std::vector<TemplateGap> gaps;
        const auto*              unit = a_roster.FindUnit(std::string(a_unit));
        if (!unit || unit->kind != UnitKind::Squad) {
            return gaps;
        }
        for (const auto& post : a_roster.posts) {
            if (post.unit != a_unit || post.auxiliary) {
                continue;
            }
            bool        filled = false;
            std::string designate;
            for (const auto& a : a_roster.assignments) {
                if (a.post != post.id) continue;
                if (a.mode == AssignmentMode::Designate) {
                    designate = a.member;
                } else {
                    filled = true;
                }
            }
            if (!filled) {
                gaps.push_back({ post.id, post.role, designate });
            }
        }
        return gaps;
    }
}
#include "domain/PostSystem.h"

#include <algorithm>

namespace SW::Domain
{
    PostSystem::PostSystem(const Roster& a_roster, const IRankQuery& a_ranks) :
        _roster(&a_roster),
        _ranks(&a_ranks)
    {}

    const Unit* PostSystem::Root() const
    {
        for (const auto& unit : _roster->units) {
            if (unit.parent.empty()) {
                return &unit;
            }
        }
        return nullptr;
    }

    std::vector<const Unit*> PostSystem::Children(std::string_view a_unit) const
    {
        std::vector<const Unit*> result;
        for (const auto& unit : _roster->units) {
            if (unit.parent == a_unit) {
                result.push_back(&unit);
            }
        }
        std::ranges::stable_sort(result, {}, [](const Unit* a) { return a->order; });
        return result;
    }

    std::vector<const Post*> PostSystem::PostsOf(std::string_view a_unit) const
    {
        std::vector<const Post*> result;
        for (const auto& post : _roster->posts) {
            if (post.unit == a_unit) {
                result.push_back(&post);
            }
        }
        std::ranges::stable_sort(result, [](const Post* a, const Post* b) {
            if (a->chief != b->chief) {
                return a->chief;
            }
            return a->order < b->order;
        });
        return result;
    }

    std::vector<const Assignment*> PostSystem::HoldersOf(std::string_view a_post) const
    {
        std::vector<const Assignment*> result;
        for (const auto& a : _roster->assignments) {
            if (a.post == a_post) {
                result.push_back(&a);
            }
        }
        std::ranges::stable_sort(result, {}, [](const Assignment* a) { return a->mode == AssignmentMode::Designate; });
        return result;
    }

    std::vector<const Assignment*> PostSystem::AssignmentsOf(std::string_view a_member) const
    {
        std::vector<const Assignment*> result;
        for (const auto& a : _roster->assignments) {
            if (a.member == a_member) {
                result.push_back(&a);
            }
        }
        std::ranges::stable_sort(result, {}, [](const Assignment* a) { return !a->primary; });
        return result;
    }

    const Assignment* PostSystem::PrimaryOf(std::string_view a_member) const
    {
        for (const auto& a : _roster->assignments) {
            if (a.member == a_member && a.primary) {
                return &a;
            }
        }
        return nullptr;
    }

    const Member* PostSystem::ChiefOf(std::string_view a_unit) const
    {
        for (const auto* post : PostsOf(a_unit)) {
            if (!post->chief) {
                continue;
            }
            for (const auto* holder : HoldersOf(post->id)) {
                return _roster->FindMember(holder->member);
            }
        }
        return nullptr;
    }

    Headcount PostSystem::CountOf(std::string_view a_unit) const
    {
        Headcount count = OwnCountOf(a_unit);
        for (const auto* child : Children(a_unit)) {
            const auto sub = CountOf(child->id);
            count.filled += sub.filled;
            count.designated += sub.designated;
            count.total += sub.total;
        }
        return count;
    }

    Headcount PostSystem::OwnCountOf(std::string_view a_unit) const
    {
        Headcount count;
        for (const auto* post : PostsOf(a_unit)) {
            if (post->auxiliary) {
                continue;
            }
            ++count.total;
            bool filled = false;
            bool designated = false;
            for (const auto* holder : HoldersOf(post->id)) {
                if (holder->mode == AssignmentMode::Designate) {
                    designated = true;
                } else {
                    filled = true;
                }
            }
            if (filled) {
                ++count.filled;
            } else if (designated) {
                ++count.designated;
            }
        }
        return count;
    }

    RankFit PostSystem::FitOf(const Assignment& a_assignment) const
    {
        const auto* post = _roster->FindPost(a_assignment.post);
        const auto  level = _ranks->LevelOf(a_assignment.member);
        if (!level) {
            return RankFit::Unranked;
        }
        if (!post || post->range.Empty()) {
            return RankFit::Fit;
        }
        if (*level < post->range.min) {
            return RankFit::UnderRanked;
        }
        if (*level > post->range.max) {
            return RankFit::OverRanked;
        }
        return RankFit::Fit;
    }

    PostGrade PostSystem::GradeOf(std::string_view a_member) const
    {
        const auto* primary = PrimaryOf(a_member);
        if (!primary) {
            return PostGrade::Unassigned;
        }
        const auto* post = _roster->FindPost(primary->post);
        return post ? post->grade : PostGrade::Unassigned;
    }
}
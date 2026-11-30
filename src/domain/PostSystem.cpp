#include "domain/PostSystem.h"

#include <algorithm>

namespace SW::Domain
{
    PostSystem::PostSystem(const Roster& a_roster) :
        _roster(&a_roster)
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

    bool PostSystem::InPost(const Assignment& a_assignment) const
    {
        const auto* member = _roster->FindMember(a_assignment.member);
        return member && member->status == MemberStatus::Active;
    }

    std::vector<const Assignment*> PostSystem::HoldersOf(std::string_view a_post) const
    {
        std::vector<const Assignment*> result;
        for (const auto& a : _roster->assignments) {
            if (a.post == a_post) {
                result.push_back(&a);
            }
        }
        std::ranges::stable_sort(result, [&](const Assignment* a, const Assignment* b) { return InPost(*a) && !InPost(*b); });
        return result;
    }

    const Assignment* PostSystem::PostOf(std::string_view a_member) const
    {
        for (const auto& a : _roster->assignments) {
            if (a.member == a_member) {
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

    Headcount PostSystem::OwnCountOf(std::string_view a_unit) const
    {
        Headcount count;
        for (const auto* post : PostsOf(a_unit)) {
            if (post->auxiliary) {
                continue;
            }
            ++count.total;
            bool filled = false;
            bool pending = false;
            for (const auto* holder : HoldersOf(post->id)) {
                (InPost(*holder) ? filled : pending) = true;
            }
            if (filled) {
                ++count.filled;
            } else if (pending) {
                ++count.notArrived;
            }
        }
        return count;
    }

    Headcount PostSystem::CountOf(std::string_view a_unit) const
    {
        Headcount count = OwnCountOf(a_unit);
        for (const auto* child : Children(a_unit)) {
            const auto sub = CountOf(child->id);
            count.filled += sub.filled;
            count.notArrived += sub.notArrived;
            count.total += sub.total;
        }
        return count;
    }

    PostGrade PostSystem::GradeOf(std::string_view a_member) const
    {
        const auto* a = PostOf(a_member);
        const auto* post = a ? _roster->FindPost(a->post) : nullptr;
        return post ? post->grade : PostGrade::Unassigned;
    }
}

#pragma once

#include <string_view>
#include <vector>

#include "domain/Types.h"

namespace SW::Domain
{
    struct Headcount
    {
        int filled{ 0 };      // posts held by a member who has joined
        int notArrived{ 0 };  // posts held only by members who have not joined yet
        int total{ 0 };       // establishment posts (auxiliary posts not counted)
    };

    // Post system: who holds which post. One post per member; no rank rules.
    class PostSystem
    {
    public:
        explicit PostSystem(const Roster& a_roster);

        [[nodiscard]] const Unit*                    Root() const;
        [[nodiscard]] std::vector<const Unit*>       Children(std::string_view a_unit) const;
        [[nodiscard]] std::vector<const Post*>       PostsOf(std::string_view a_unit) const;
        [[nodiscard]] std::vector<const Assignment*> HoldersOf(std::string_view a_post) const;  // members in post first
        [[nodiscard]] const Assignment*              PostOf(std::string_view a_member) const;   // nullptr = unassigned
        [[nodiscard]] const Member*                  ChiefOf(std::string_view a_unit) const;
        [[nodiscard]] Headcount                      CountOf(std::string_view a_unit) const;     // recursive
        [[nodiscard]] Headcount                      OwnCountOf(std::string_view a_unit) const;  // this unit's own posts only
        [[nodiscard]] PostGrade                      GradeOf(std::string_view a_member) const;
        [[nodiscard]] bool                           InPost(const Assignment& a_assignment) const;  // holder has joined

    private:
        const Roster* _roster;
    };
}

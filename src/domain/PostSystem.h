#pragma once

#include <string_view>
#include <vector>

#include "domain/RankSystem.h"
#include "domain/Types.h"

namespace SW::Domain
{
    struct Headcount
    {
        int filled{ 0 };      // posts with at least one formal / acting holder (designate not counted)
        int designated{ 0 };  // posts only held by a designate
        int total{ 0 };       // establishment posts (auxiliary posts not counted)
    };

    // Post system (read-only in v0.1). Reads ranks only through IRankQuery.
    class PostSystem
    {
    public:
        PostSystem(const Roster& a_roster, const IRankQuery& a_ranks);

        [[nodiscard]] const Unit*                     Root() const;
        [[nodiscard]] std::vector<const Unit*>        Children(std::string_view a_unit) const;
        [[nodiscard]] std::vector<const Post*>        PostsOf(std::string_view a_unit) const;
        [[nodiscard]] std::vector<const Assignment*>  HoldersOf(std::string_view a_post) const;
        [[nodiscard]] std::vector<const Assignment*>  AssignmentsOf(std::string_view a_member) const;  // primary first
        [[nodiscard]] const Assignment*               PrimaryOf(std::string_view a_member) const;     // nullptr = unassigned
        [[nodiscard]] const Member*                   ChiefOf(std::string_view a_unit) const;          // holder of the chief post
        [[nodiscard]] Headcount                       CountOf(std::string_view a_unit) const;          // recursive
        [[nodiscard]] Headcount                       OwnCountOf(std::string_view a_unit) const;       // this unit's own posts only
        [[nodiscard]] RankFit                         FitOf(const Assignment& a_assignment) const;
        [[nodiscard]] PostGrade                       GradeOf(std::string_view a_member) const;        // of the primary post

    private:
        const Roster*     _roster;
        const IRankQuery* _ranks;
    };
}
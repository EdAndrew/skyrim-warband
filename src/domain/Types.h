#pragma once

// Domain types shared by the post system and the rank system.
// This layer must not depend on the game (RE/SKSE), SMF or JSON so it can be unit tested.

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "domain/FormRef.h"

namespace SW::Domain
{
    enum class MemberStatus { Active, Designate, Recruiting, NotJoined, Left };
    enum class Track { Regular, Smart };  // NFF regular / smart officer
    enum class UnitKind { Command, Council, Department, Regiment, Squad, Detachment };
    enum class PostGrade : std::uint8_t { Unassigned = 0, Soldier, Officer, Squad, Department, Council, Supreme };
    enum class Role { Command, Staff, Melee, Mage, Healer, Ranged, Scout, Clerk, Storekeeper, Other };
    enum class AssignmentMode { Formal, Acting, Concurrent, Designate };  // appointed / acting / concurrent / designate
    enum class RankType { Regular, Brevet, Honorary };
    enum class RankCategory { Enlisted, Nco, CompanyOfficer, FieldOfficer, General, Supreme };
    enum class RankFit { Fit, UnderRanked, OverRanked, Unranked };  // derived, never saved

    struct Member
    {
        std::string                  id;
        std::string                  name;
        std::string                  title;
        std::string                  bio;
        std::string                  notes;
        std::string                  joined;
        std::string                  identityFaction;  // EditorID in SkyrimWarband.esp, e.g. SW_ID_Sofia
        std::vector<FormRef>         forms;            // NPC base forms; several for followers with variants
        std::optional<std::uint32_t> nexusId;
        MemberStatus                 status{ MemberStatus::Active };
        Track                        track{ Track::Smart };
        bool                         isPlayer{ false };

        friend bool operator==(const Member&, const Member&) = default;
    };

    struct Unit
    {
        std::string id;
        std::string name;
        std::string parent;  // empty for the root
        std::string location;
        UnitKind    kind{ UnitKind::Department };
        int         order{ 0 };
    };

    struct RankRange
    {
        std::string minCode;  // e.g. "R9"; empty = no requirement
        std::string maxCode;
        int         min{ 0 };  // resolved levels, 0 = no requirement
        int         max{ 0 };

        [[nodiscard]] bool Empty() const { return min == 0 && max == 0; }
    };

    struct Post
    {
        std::string id;
        std::string unit;
        std::string name;
        PostGrade   grade{ PostGrade::Soldier };
        Role        role{ Role::Other };
        RankRange   range;
        int         slots{ 1 };
        bool        chief{ false };
        bool        auxiliary{ false };  // honorary / side duty, not counted in the establishment
        int         order{ 0 };
    };

    struct Assignment
    {
        std::string    member;
        std::string    post;
        std::string    since;           // display date from the preset (free text)
        float          sinceDays{ -1.0f };  // game days passed when it took effect (-1 = unknown)
        AssignmentMode mode{ AssignmentMode::Formal };
        bool           primary{ true };

        friend bool operator==(const Assignment&, const Assignment&) = default;
    };

    struct RankDef
    {
        std::string  code;  // R1..R13
        int          level{ 0 };
        RankCategory category{ RankCategory::Enlisted };
    };

    struct RankGrant
    {
        std::string member;
        std::string rank;
        std::string since;               // display date from the preset (free text)
        float       sinceDays{ -1.0f };  // game days passed when granted (-1 = unknown); time in rank
        RankType    type{ RankType::Regular };

        friend bool operator==(const RankGrant&, const RankGrant&) = default;
    };

    // Immutable after loading and validation.
    struct Roster
    {
        std::vector<Member>     members;
        std::vector<Unit>       units;
        std::vector<Post>       posts;
        std::vector<Assignment> assignments;
        std::vector<RankDef>    ladder;
        std::vector<RankGrant>  grants;

        std::unordered_map<std::string, std::size_t> memberIndex;
        std::unordered_map<std::string, std::size_t> unitIndex;
        std::unordered_map<std::string, std::size_t> postIndex;
        std::unordered_map<std::string, std::size_t> rankIndex;

        void RebuildIndexes();

        [[nodiscard]] const Member*  FindMember(const std::string& a_id) const;
        [[nodiscard]] const Unit*    FindUnit(const std::string& a_id) const;
        [[nodiscard]] const Post*    FindPost(const std::string& a_id) const;
        [[nodiscard]] const RankDef* FindRank(const std::string& a_code) const;
    };
}
#pragma once

// Domain types. Simplified model (2026-11-30): one post per member, posts and ranks are independent
// labels without rules between them. This layer must not depend on the game, SMF or JSON.

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "domain/FormRef.h"

namespace SW::Domain
{
    // v0.25: Active (in the warband), NotJoined, Left. Designate / Recruiting are only read from old data
    // and mapped to NotJoined on load.
    enum class MemberStatus { Active, Designate, Recruiting, NotJoined, Left };
    enum class Track { Regular, Smart };  // NFF regular / smart officer
    enum class UnitKind { Command, Council, Department, Regiment, Squad, Detachment };
    enum class PostGrade : std::uint8_t { Unassigned = 0, Soldier, Officer, Squad, Department, Council, Supreme };
    enum class Role { Command, Staff, Melee, Mage, Healer, Ranged, Scout, Clerk, Storekeeper, Other };
    // v0.31: five Lore categories for the nine-rank ladder. Old names (companyOfficer, fieldOfficer,
    // general) are still accepted when reading JSON, see Names::kRankCategory.
    enum class RankCategory { Enlisted, Nco, Officer, SeniorOfficer, Supreme };

    struct Member
    {
        std::string                  id;
        std::string                  name;
        std::string                  title;
        std::string                  bio;
        std::string                  notes;
        std::string                  nameZh;   // inline Chinese texts (plan files); empty = use lang data.json / English
        std::string                  titleZh;
        std::string                  bioZh;
        std::string                  plannedPost;  // post she takes up when she joins (if vacant); members who have not joined hold no post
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
        std::string nameZh;  // inline Chinese name from a plan file (empty = lang data.json)
        std::string parent;  // empty for the root
        std::string location;
        UnitKind    kind{ UnitKind::Department };
        int         order{ 0 };

        friend bool operator==(const Unit&, const Unit&) = default;
    };

    struct Post
    {
        std::string id;
        std::string unit;
        std::string name;
        std::string nameZh;                       // inline Chinese name from a plan file (empty = lang data.json)
        std::string type;                         // post type (Names::kPostTypes), drives the generic report line of posts without a number
        int         num{ 0 };                     // stable number for the SW_Post faction (1-99, 0 = custom post: SW_Post = type code)
        PostGrade   grade{ PostGrade::Soldier };  // drives generic dialogue only
        Role        role{ Role::Other };
        int         slots{ 1 };
        bool        chief{ false };
        bool        auxiliary{ false };  // not counted in the establishment (e.g. reserve)
        int         order{ 0 };

        friend bool operator==(const Post&, const Post&) = default;
    };

    // A member holds at most one post. Only members in the warband (Active) hold posts.
    struct Assignment
    {
        std::string member;
        std::string post;
        std::string since;               // display date from the preset (free text)
        float       sinceDays{ -1.0f };  // game days passed when it took effect (-1 = unknown)

        friend bool operator==(const Assignment&, const Assignment&) = default;
    };

    // The Lore ladder has nine ranks; the validator rejects any other level.
    inline constexpr int kMaxRankLevel = 9;

    struct RankDef
    {
        std::string  code;  // R1..R9 (kMaxRankLevel)
        int          level{ 0 };
        RankCategory category{ RankCategory::Enlisted };
    };

    struct RankGrant
    {
        std::string member;
        std::string rank;
        std::string since;               // display date from the preset (free text)
        float       sinceDays{ -1.0f };  // game days passed when granted (-1 = unknown)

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
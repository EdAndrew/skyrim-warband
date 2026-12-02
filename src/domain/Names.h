#pragma once

#include <array>
#include <optional>
#include <string_view>
#include <utility>

#include "domain/State.h"
#include "domain/Types.h"

// Stable lower-camel names for enums. Used by the JSON files and as localization key suffixes
// (e.g. "status." + ToName(MemberStatus::Left) -> "status.left").
namespace SW::Domain::Names
{
    template <class E, std::size_t N>
    using Table = std::array<std::pair<std::string_view, E>, N>;

    inline constexpr Table<MemberStatus, 5> kMemberStatus{ {
        { "active", MemberStatus::Active },
        { "designate", MemberStatus::Designate },
        { "recruiting", MemberStatus::Recruiting },
        { "notJoined", MemberStatus::NotJoined },
        { "left", MemberStatus::Left },
    } };
    inline constexpr Table<Track, 2> kTrack{ { { "regular", Track::Regular }, { "smart", Track::Smart } } };
    inline constexpr Table<UnitKind, 6> kUnitKind{ {
        { "command", UnitKind::Command },
        { "council", UnitKind::Council },
        { "department", UnitKind::Department },
        { "regiment", UnitKind::Regiment },
        { "squad", UnitKind::Squad },
        { "detachment", UnitKind::Detachment },
    } };
    inline constexpr Table<PostGrade, 7> kPostGrade{ {
        { "unassigned", PostGrade::Unassigned },
        { "soldier", PostGrade::Soldier },
        { "officer", PostGrade::Officer },
        { "squad", PostGrade::Squad },
        { "department", PostGrade::Department },
        { "council", PostGrade::Council },
        { "supreme", PostGrade::Supreme },
    } };
    inline constexpr Table<Role, 10> kRole{ {
        { "command", Role::Command },
        { "staff", Role::Staff },
        { "melee", Role::Melee },
        { "mage", Role::Mage },
        { "healer", Role::Healer },
        { "ranged", Role::Ranged },
        { "scout", Role::Scout },
        { "clerk", Role::Clerk },
        { "storekeeper", Role::Storekeeper },
        { "other", Role::Other },
    } };
    // New names come first so ToName() always writes the v0.31 key. The three legacy names remain
    // readable for old ladder.json / co-save data but are never written out again.
    inline constexpr Table<RankCategory, 8> kRankCategory{ {
        { "enlisted", RankCategory::Enlisted },
        { "nco", RankCategory::Nco },
        { "officer", RankCategory::Officer },
        { "seniorOfficer", RankCategory::SeniorOfficer },
        { "supreme", RankCategory::Supreme },
        { "companyOfficer", RankCategory::Officer },
        { "fieldOfficer", RankCategory::SeniorOfficer },
        { "general", RankCategory::SeniorOfficer },
    } };

    inline constexpr Table<OrderKind, 22> kOrderKind{ {
        { "founding", OrderKind::Founding },
        { "appoint", OrderKind::Appoint },
        { "transfer", OrderKind::Transfer },
        { "dismiss", OrderKind::Dismiss },
        { "setMode", OrderKind::SetMode },
        { "enlist", OrderKind::Enlist },
        { "discharge", OrderKind::Discharge },
        { "grantRank", OrderKind::GrantRank },
        { "promote", OrderKind::Promote },
        { "demote", OrderKind::Demote },
        { "revokeRank", OrderKind::RevokeRank },
        { "mergePreset", OrderKind::MergePreset },
        { "custom", OrderKind::Custom },
        { "restructure", OrderKind::Restructure },
        { "importPlan", OrderKind::ImportPlan },
        { "createStation", OrderKind::CreateStation },
        { "moveStation", OrderKind::MoveStation },
        { "renameStation", OrderKind::RenameStation },
        { "removeStation", OrderKind::RemoveStation },
        { "setUnitStation", OrderKind::SetUnitStation },
        { "setMemberStation", OrderKind::SetMemberStation },
        { "loreMigration", OrderKind::LoreMigration },
    } };
    inline constexpr Table<OrderStatus, 3> kOrderStatus{ {
        { "inForce", OrderStatus::InForce },
        { "revoked", OrderStatus::Revoked },
        { "draft", OrderStatus::Draft },
    } };
    inline constexpr Table<ChangeKind, 9> kChangeKind{ {
        { "initial", ChangeKind::Initial },
        { "appointed", ChangeKind::Appointed },
        { "transferred", ChangeKind::Transferred },
        { "dismissed", ChangeKind::Dismissed },
        { "modeChanged", ChangeKind::ModeChanged },
        { "granted", ChangeKind::Granted },
        { "promoted", ChangeKind::Promoted },
        { "demoted", ChangeKind::Demoted },
        { "revoked", ChangeKind::Revoked },
    } };

    // Post types (posts.json "type"). Custom posts (num 0) write SW_Post = code, which selects the generic
    // report line of that type (tools/esp/gen_report_dialogue.py, esp/src/report_lines.json "postTypes").
    // Never change a code; add new types at the end.
    struct PostTypeDef
    {
        std::string_view name;
        int              code;
    };
    inline constexpr std::array<PostTypeDef, 20> kPostTypes{ {
        { "commander", 100 },
        { "president", 101 },
        { "chiefOfStaff", 102 },
        { "director", 103 },
        { "secretary", 104 },
        { "healer", 105 },
        { "regimentCommander", 106 },
        { "guard", 107 },
        { "archer", 108 },
        { "mage", 109 },
        { "attache", 110 },
        { "reservist", 111 },
        { "squadLeader", 112 },
        { "melee", 113 },
        { "scout", 114 },
        { "staffOfficer", 115 },
        { "clerk", 116 },
        { "quartermaster", 117 },
        { "envoy", 118 },
        { "other", 119 },
    } };

    [[nodiscard]] constexpr bool IsPostType(std::string_view a_name)
    {
        for (const auto& t : kPostTypes) {
            if (t.name == a_name) {
                return true;
            }
        }
        return false;
    }

    // SW_Post rank of a custom post: the code of its type ("other" when unknown).
    [[nodiscard]] constexpr int PostTypeCode(std::string_view a_name)
    {
        for (const auto& t : kPostTypes) {
            if (t.name == a_name) {
                return t.code;
            }
        }
        return 119;
    }

    template <class E, std::size_t N>
    constexpr std::optional<E> FromName(std::string_view a_name, const Table<E, N>& a_table)
    {
        for (const auto& [name, value] : a_table) {
            if (name == a_name) {
                return value;
            }
        }
        return std::nullopt;
    }

    template <class E, std::size_t N>
    constexpr std::string_view ToName(E a_value, const Table<E, N>& a_table)
    {
        for (const auto& [name, value] : a_table) {
            if (value == a_value) {
                return name;
            }
        }
        return {};
    }

    inline std::string_view ToName(MemberStatus a) { return ToName(a, kMemberStatus); }
    inline std::string_view ToName(Track a) { return ToName(a, kTrack); }
    inline std::string_view ToName(UnitKind a) { return ToName(a, kUnitKind); }
    inline std::string_view ToName(PostGrade a) { return ToName(a, kPostGrade); }
    inline std::string_view ToName(Role a) { return ToName(a, kRole); }
    inline std::string_view ToName(RankCategory a) { return ToName(a, kRankCategory); }
    inline std::string_view ToName(OrderKind a) { return ToName(a, kOrderKind); }
    inline std::string_view ToName(OrderStatus a) { return ToName(a, kOrderStatus); }
    inline std::string_view ToName(ChangeKind a) { return ToName(a, kChangeKind); }
}
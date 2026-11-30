#pragma once

#include <array>
#include <optional>
#include <string_view>
#include <utility>

#include "domain/State.h"
#include "domain/Types.h"

// Stable lower-camel names for enums. Used by the JSON files and as localization key suffixes
// (e.g. "mode." + ToName(AssignmentMode::Acting) -> "mode.acting").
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
    inline constexpr Table<AssignmentMode, 4> kAssignmentMode{ {
        { "formal", AssignmentMode::Formal },
        { "acting", AssignmentMode::Acting },
        { "concurrent", AssignmentMode::Concurrent },
        { "designate", AssignmentMode::Designate },
    } };
    inline constexpr Table<RankType, 3> kRankType{ {
        { "regular", RankType::Regular },
        { "brevet", RankType::Brevet },
        { "honorary", RankType::Honorary },
    } };
    inline constexpr Table<RankCategory, 6> kRankCategory{ {
        { "enlisted", RankCategory::Enlisted },
        { "nco", RankCategory::Nco },
        { "companyOfficer", RankCategory::CompanyOfficer },
        { "fieldOfficer", RankCategory::FieldOfficer },
        { "general", RankCategory::General },
        { "supreme", RankCategory::Supreme },
    } };
    inline constexpr Table<RankFit, 4> kRankFit{ {
        { "fit", RankFit::Fit },
        { "underRanked", RankFit::UnderRanked },
        { "overRanked", RankFit::OverRanked },
        { "unranked", RankFit::Unranked },
    } };

    inline constexpr Table<OrderKind, 11> kOrderKind{ {
        { "founding", OrderKind::Founding },
        { "appoint", OrderKind::Appoint },
        { "transfer", OrderKind::Transfer },
        { "dismiss", OrderKind::Dismiss },
        { "setMode", OrderKind::SetMode },
        { "enlist", OrderKind::Enlist },
        { "discharge", OrderKind::Discharge },
        { "grantRank", OrderKind::GrantRank },
        { "promote", OrderKind::Promote },
        { "mergePreset", OrderKind::MergePreset },
        { "custom", OrderKind::Custom },
    } };
    inline constexpr Table<OrderStatus, 3> kOrderStatus{ {
        { "inForce", OrderStatus::InForce },
        { "revoked", OrderStatus::Revoked },
        { "draft", OrderStatus::Draft },
    } };
    inline constexpr Table<ChangeKind, 8> kChangeKind{ {
        { "initial", ChangeKind::Initial },
        { "appointed", ChangeKind::Appointed },
        { "transferred", ChangeKind::Transferred },
        { "dismissed", ChangeKind::Dismissed },
        { "modeChanged", ChangeKind::ModeChanged },
        { "granted", ChangeKind::Granted },
        { "promoted", ChangeKind::Promoted },
        { "revoked", ChangeKind::Revoked },
    } };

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
    inline std::string_view ToName(AssignmentMode a) { return ToName(a, kAssignmentMode); }
    inline std::string_view ToName(RankType a) { return ToName(a, kRankType); }
    inline std::string_view ToName(RankCategory a) { return ToName(a, kRankCategory); }
    inline std::string_view ToName(RankFit a) { return ToName(a, kRankFit); }
    inline std::string_view ToName(OrderKind a) { return ToName(a, kOrderKind); }
    inline std::string_view ToName(OrderStatus a) { return ToName(a, kOrderStatus); }
    inline std::string_view ToName(ChangeKind a) { return ToName(a, kChangeKind); }
}
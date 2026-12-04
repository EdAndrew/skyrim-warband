#pragma once

// Dynamic warband state (v0.2): what changed in this save game since the preset.
// Stored in the SKSE co-save; the preset JSON is never modified.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "domain/IntelProvider.h"
#include "domain/Types.h"
#include "domain/Validation.h"

namespace SW::Domain
{
    struct GameDate
    {
        float days{ 0.0f };  // game days passed (Calendar::GetDaysPassed)
        int   year{ 0 };     // 4E year
        int   month{ 0 };    // 0..11
        int   day{ 0 };      // 1..31

        friend bool operator==(const GameDate&, const GameDate&) = default;
    };

    // SetMode is kept only to display orders from saves made before the simplification.
    enum class OrderKind { Founding, Appoint, Transfer, Dismiss, SetMode, Enlist, Discharge, GrantRank, Promote, Demote, RevokeRank, MergePreset, Custom, Restructure, ImportPlan,
        CreateStation, MoveStation, RenameStation, RemoveStation, SetUnitStation, SetMemberStation, LoreMigration };  // v0.31 Lore migration (appended)
    enum class OrderStatus { InForce, Revoked, Draft };
    enum class ChangeKind { Initial, Appointed, Transferred, Dismissed, ModeChanged, Granted, Promoted, Demoted, Revoked };

    struct Order
    {
        int                                              number{ 0 };
        GameDate                                         date;
        OrderKind                                        kind{ OrderKind::Custom };
        std::vector<std::pair<std::string, std::string>> args;  // text is generated from kind + args in the current language
        OrderStatus                                      status{ OrderStatus::InForce };

        friend bool operator==(const Order&, const Order&) = default;
    };

    struct PostRecord  // post history (HR-04)
    {
        int         order{ 0 };
        GameDate    date;
        std::string member;
        std::string post;
        ChangeKind  change{ ChangeKind::Initial };

        friend bool operator==(const PostRecord&, const PostRecord&) = default;
    };

    struct RankRecord  // rank history (RNK-09)
    {
        int         order{ 0 };
        GameDate    date;
        std::string member;
        std::string from;
        std::string to;
        ChangeKind  change{ ChangeKind::Initial };

        friend bool operator==(const RankRecord&, const RankRecord&) = default;
    };

    struct MemberState
    {
        std::string             id;
        MemberStatus            status{ MemberStatus::Active };
        std::optional<GameDate> joined;
        std::optional<GameDate> left;

        friend bool operator==(const MemberState&, const MemberState&) = default;
    };

    // v0.25 stations: a runtime XMarker where members live while they are not following the Commander.
    struct StationPlace
    {
        std::uint32_t markerFormId{ 0 };   // runtime reference (FF......), saved with the game
        std::string   location;            // location name for display, may be empty
        std::string   cell;                // cell name or editor id for display
        float         x{ 0.0f }, y{ 0.0f }, z{ 0.0f };

        friend bool operator==(const StationPlace&, const StationPlace&) = default;
    };

    struct Station
    {
        std::string   id;     // "st1", "st2", ... never reused
        std::string   name;   // free text, defaults to the location name
        std::uint32_t markerFormId{ 0 };
        std::string   location;
        std::string   cell;
        float         x{ 0.0f }, y{ 0.0f }, z{ 0.0f };

        void                       SetPlace(const StationPlace& a_place);
        [[nodiscard]] StationPlace Place() const;

        friend bool operator==(const Station&, const Station&) = default;
    };

    struct WarbandState
    {
        // 2: one post per member, no appointment modes / rank types
        // 3 (v0.25): the structure (units, posts) lives in the save; members: active / not joined / left, planned posts
        // 4 (v0.31): nine-rank Lore ladder, rank codes inside the save are remapped on load
        static constexpr int kSchemaVersion = 4;

        int                      schemaVersion{ kSchemaVersion };
        std::string              presetId;
        std::string              presetVersion;
        std::vector<Unit>        units;         // structure of this warband (empty = preset structure, e.g. before migration)
        std::vector<Post>        posts;
        std::vector<Member>      extraMembers;  // enlisted in game, not part of the preset
        std::vector<MemberState> members;
        std::vector<Assignment>  assignments;
        std::vector<RankGrant>   grants;
        std::vector<Order>       orders;
        std::vector<PostRecord>  postHistory;
        std::vector<RankRecord>  rankHistory;
        int                      nextOrder{ 1 };

        // v0.25 stations (absent in older co-saves = empty). The headquarters station is simply the
        // unitStations entry of the root unit.
        std::vector<Station>                             stations;
        std::vector<std::pair<std::string, std::string>> unitStations;     // unit id -> station id
        std::vector<std::pair<std::string, std::string>> memberStations;   // member id -> personal station id
        std::uint32_t                                    parkingMarker{ 0 };   // StationSync parking marker
        int                                              nextStation{ 1 };

        // 0.3.2 intelligence officer: optional anti-repeat / cooldown memory. Absent in older
        // co-saves (= defaults), so kSchemaVersion stays 4 (docs/18 5.4, option A).
        IntelHistory intelHistory;

        [[nodiscard]] const MemberState* FindMember(std::string_view a_id) const;
        int                              IssueOrder(const GameDate& a_date, OrderKind a_kind, std::vector<std::pair<std::string, std::string>> a_args);

        friend bool operator==(const WarbandState&, const WarbandState&) = default;
    };

    // First state of a save game: everything from the preset (structure included), recorded as Order No. 1 (founding).
    [[nodiscard]] WarbandState InitialState(const Roster& a_preset, const GameDate& a_today, std::string a_presetId, std::string a_presetVersion);

    // Effective roster = the state's structure (units, posts; the preset's when the state has none) + preset ladder
    // + preset and extra members with the state's statuses, assignments and grants. Members missing from the state
    // count as "not joined"; only active members hold posts.
    [[nodiscard]] Roster Compose(const Roster& a_preset, const WarbandState& a_state, ValidationReport& a_report);

    // Preset members that this state does not know yet (preset updated after the save was made).
    [[nodiscard]] std::vector<std::string> NewPresetMembers(const Roster& a_preset, const WarbandState& a_state);

    // Adds those members with their preset status, posts and ranks under one order. Returns how many were added.
    int MergeNewMembers(WarbandState& a_state, const Roster& a_preset, const GameDate& a_today);
}
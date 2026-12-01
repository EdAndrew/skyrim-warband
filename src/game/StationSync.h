#pragma once

// Stations (v0.25): low-level game side. A station is a runtime XMarker; a posted member is forced into a
// reference alias of SW_StationQuest whose sandbox package (radius 1200, only while not a player teammate)
// points at the marker alias of the same slot. Same mechanism as My Home Is Your Home, without scripts.
// All functions: main thread only.
namespace SW::Game::StationSync
{
    struct MarkerInfo
    {
        std::uint32_t formId{ 0 };   // runtime reference (FF......), saved with the game
        std::string   location;      // location name (e.g. "Breezehome"), may be empty in the wilderness
        std::string   cell;          // cell name or editor id
        float         x{ 0 }, y{ 0 }, z{ 0 };
    };

    struct Posting
    {
        std::string   member;   // member id (for logs)
        RE::Actor*    actor{ nullptr };
        std::uint32_t marker{ 0 };
    };

    struct ApplyResult
    {
        int                      filled{ 0 };
        int                      parked{ 0 };
        int                      reset{ 0 };     // members whose AI was reset because their slot or marker changed
        std::vector<std::string> skipped;   // members without actor or marker, or over the slot limit
    };

    [[nodiscard]] int SlotCount();                       // 48

    [[nodiscard]] std::optional<MarkerInfo> CreateMarkerAtPlayer();
    bool                                    MoveMarkerToPlayer(std::uint32_t a_marker, MarkerInfo* a_info = nullptr);
    [[nodiscard]] std::optional<MarkerInfo> Describe(std::uint32_t a_marker);
    void                                    DeleteMarker(std::uint32_t a_marker);
    void                                    MovePlayerTo(std::uint32_t a_marker);

    // Parking marker: unused slots point at it. Created on first use; the caller saves its form id.
    [[nodiscard]] std::uint32_t ParkingMarker();
    void                        SetParkingMarker(std::uint32_t a_marker);

    // After a game load: replace the remembered slot holders (pointers from the previous session may be stale)
    // with the actors currently in the quest's member aliases.
    void ResyncSlots();

    // Makes the slots match the postings (slot order = posting order); unused slots are parked.
    ApplyResult Apply(const std::vector<Posting>& a_postings);

    // The member's persistent actor (loaded or not) from her base forms.
    [[nodiscard]] RE::Actor* ActorOf(const std::vector<RE::TESNPC*>& a_npcs);

    // What slot i currently holds (alias fills are saved with the game): actor and marker references.
    struct SlotInfo
    {
        RE::Actor*         actor{ nullptr };
        RE::TESObjectREFR* marker{ nullptr };
    };
    [[nodiscard]] SlotInfo Slot(int a_index);

    // Debug text: slot, current package EditorID / form id, teammate flag.
    [[nodiscard]] std::string Status(RE::Actor* a_actor);
}
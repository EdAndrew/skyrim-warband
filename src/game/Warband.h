#pragma once

#include <atomic>
#include <mutex>
#include <thread>
#include <unordered_set>

#include "domain/Commands.h"
#include "domain/MemberSheet.h"
#include "domain/Plan.h"
#include "domain/PostSystem.h"
#include "domain/RankSystem.h"
#include "domain/State.h"
#include "domain/Types.h"
#include "domain/Validation.h"
#include "game/MemberSheetReader.h"

// Runtime owner of the warband data. The roster is loaded once at plugin load;
// the runtime snapshot is rebuilt on the main thread and read by the UI thread.
namespace SW::Game
{
    enum class Presence
    {
        NotInstalled,  // plugin missing or form not found
        Unloaded,      // installed, not near the player
        Nearby,
        Following,
        Dead
    };

    struct MemberRuntime
    {
        bool        installed{ false };
        std::string formText;   // "Plugin.esp|0x000800" of the resolved form
        Presence    presence{ Presence::NotInstalled };
        std::string location;   // current location name when loaded
        bool        loaded{ false };   // a loaded actor was found (live values below are valid)
        bool        inCombat{ false };
        float       health{ 1.0f };    // current / permanent health, 0..1
        bool        teammate{ false };  // v0.25: following the player: IsPlayerTeammate, or a Follow-type package (followers with their own follow system)
        bool        exempt{ false };    // exempt from stations (her own mod decides where she goes)
        std::string package;        // developer tools: current AI package "Plugin.esp|0x000800" (loaded actors)
    };

    enum class HealthLevel { Info, Warning, Error };

    struct HealthItem
    {
        HealthLevel level{ HealthLevel::Warning };
        std::string key;   // localization key, e.g. "health.espMissing"
        std::string arg;   // value for the {arg} placeholder
    };

    struct RuntimeSnapshot
    {
        std::unordered_map<std::string, MemberRuntime> members;
        std::vector<HealthItem>                         health;
        bool                                             inGame{ false };
        Domain::GameDate                                 today;   // game date at the last refresh (for previews on the UI thread)
        std::string                                      playerLocation;   // v0.25: default station name / preview
        std::string                                      playerCell;
    };

    // Immutable snapshot shown by the UI: preset structure composed with the save game's state.
    struct Model
    {
        Domain::Roster           roster;
        Domain::ValidationReport report;
        Domain::RankSystem       ranks;
        Domain::PostSystem       posts;
        Domain::WarbandState     state;     // empty before a save is loaded
        bool                     hasState{ false };
        Domain::Roster           preset;    // preset structure, needed for command previews

        explicit Model(Domain::Roster a_roster, Domain::ValidationReport a_report, Domain::WarbandState a_state = {}, bool a_hasState = false) :
            roster(std::move(a_roster)), report(std::move(a_report)), ranks(roster), posts(roster), state(std::move(a_state)), hasState(a_hasState) {}
        Model(const Model&) = delete;
        Model& operator=(const Model&) = delete;
    };

    class Warband
    {
    public:
        [[nodiscard]] static Warband& Get();

        void Load();                    // plugin load: read and validate the preset
        void OnDataLoaded();            // resolve forms, inject factions, static health
        void OnGameLoaded();            // after load / new game: initialise state if needed, re-inject factions, refresh

        // Co-save (SKSE serialization), main thread
        void InstallCoSave();
        void OnSave(SKSE::SerializationInterface* a_intfc);
        void OnLoad(SKSE::SerializationInterface* a_intfc);
        void OnRevert();

        // Developer / settings actions (main thread)
        void MergePresetMembers();
        void OnStationExemptChanged();  // main thread: re-sync after the exempt list changed
        void Submit(Domain::Command a_command);   // UI thread: execute on the main thread, issue the order, notify
        [[nodiscard]] bool ExportState() const;   // writes <user dir>/exports/<timestamp>.json

        // 0.3.2 intel history: main thread only. Publishes a new model so the next briefing sees the memory.
        void CommitIntelHistory(Domain::IntelHistory a_history);

        // v0.25 stations (UI thread: queued to the main thread). Markers are placed / moved before the order is issued.
        void CreateStationHere(std::string a_name);    // empty name = current location name
        void MoveStationHere(std::string a_station);
        void GoToStation(std::string a_station);       // teleports the Commander to the station marker

        void RequestRefresh();          // UI thread: queue a throttled runtime refresh

        // 0.3.3 member sheet. RequestSheet is cheap and may be called every frame while the sheet is open:
        // it queues one main-thread read per member per second. GetSheet returns the latest immutable snapshot.
        void RequestSheet(const std::string& a_member);   // UI thread
        [[nodiscard]] std::shared_ptr<const Domain::MemberSheet> GetSheet(const std::string& a_member) const;   // UI thread
        [[nodiscard]] MemberSheetReader::Target SheetTarget(const std::string& a_member);   // main thread only: her forms + actor
        void ClearSheets();             // main thread: forget cached sheets (new game / load)
        void SetHelloChance(int a_percent);   // UI thread: write GLOB SW_HelloChance on the main thread
        void ApplyHelloChance();        // main thread: Settings::helloChance -> SW_HelloChance (globals reset on load)

        [[nodiscard]] std::shared_ptr<const Model>           GetModel() const { return std::atomic_load(&_model); }
        [[nodiscard]] std::shared_ptr<const RuntimeSnapshot> GetRuntime() const { return std::atomic_load(&_runtime); }

    private:
        void InjectFactions(std::string_view a_phase);
        const std::vector<RE::TESNPC*>& NpcsOf(const Domain::Member& a_member);   // resolves members enlisted in game on demand
        void Publish(Domain::WarbandState a_state, bool a_hasState);   // compose and publish a new model
        [[nodiscard]] Domain::GameDate Today() const;
        void Refresh();                 // main thread
        bool ExecuteCommand(const Domain::Command& a_command);   // main thread: execute, publish, sync, notify; false = rejected
        // main thread: posted members -> SW_StationQuest slots. moveNow = members whose station an order just changed;
        // those who are far away, not loaded and not following are moved to the new station at once (setting).
        void SyncStations(const std::unordered_set<std::string>* a_moveNow = nullptr);
        void CheckStationMarkers();     // main thread, after load: health warning for lost markers
        [[nodiscard]] bool IsExempt(const std::string& a_member) const;

        std::shared_ptr<const Model>           _model;
        Domain::Roster                          _preset;              // validated preset, never changes after Load
        std::vector<Domain::PlanMember>         _legacy;              // v0.2 preset members, for the schema 2 -> 3 migration
        int                                     _migrationOrder{ 0 }; // order recorded by the save migration; dated when the game has loaded
        std::string                             _presetVersion;
        Domain::WarbandState                    _state;               // main thread only
        bool                                    _stateLoaded{ false };  // a record was read from the co-save
        bool                                    _needsInit{ true };     // reset by revert, cleared after init / load
        std::vector<HealthItem>                 _stateHealth;
        std::string                             _lastHealthLog;
        std::string                             _pendingNotice;   // HUD notification key shown after the game loaded
        std::shared_ptr<const RuntimeSnapshot> _runtime{ std::make_shared<RuntimeSnapshot>() };

        std::unordered_map<std::string, std::vector<RE::TESNPC*>> _npcs;  // member id -> resolved base forms
        std::unordered_map<std::string, RE::TESFaction*>         _factions;  // EditorID -> faction
        RE::TESGlobal*                                            _helloChance{ nullptr };  // SW_HelloChance
        std::vector<HealthItem>                                   _staticHealth;
        std::atomic<bool>                                         _refreshQueued{ false };
        std::atomic<long long>                                    _lastRefreshMs{ 0 };

        // 0.3.3 sheet snapshots: copy-on-write map published as an immutable shared_ptr, like _runtime.
        using SheetMap = std::unordered_map<std::string, std::shared_ptr<const Domain::MemberSheet>>;
        void BuildSheet(const std::string& a_member);   // main thread
        std::shared_ptr<const SheetMap>                           _sheets{ std::make_shared<SheetMap>() };
        mutable std::mutex                                        _sheetLock;       // guards _sheetLastMs only
        std::unordered_map<std::string, long long>                _sheetLastMs;
    };
}
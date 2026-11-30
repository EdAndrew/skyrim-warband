#pragma once

// Technical spikes for v0.2 (S-11, S-12, S-16). Developer tools only.
namespace SW::Spikes
{
    // ---------------------------------------------------------------- S-11 co-save
    struct CoSaveStatus
    {
        bool        loadedRecord{ false };  // a record was read by the last load callback
        int         counter{ 0 };           // value currently held (saved on next save)
        std::string payload;                // JSON text currently held
        std::string lastEvent;              // "save", "load", "revert"
        int         saves{ 0 }, loads{ 0 }, reverts{ 0 };
    };

    void               InstallCoSave();      // call from SKSEPluginLoad
    void               BumpCounter();        // UI: queue +1 on the main thread
    [[nodiscard]] CoSaveStatus GetCoSaveStatus();

    // ---------------------------------------------------------------- S-12 runtime faction rank change
    // Sets the rank of a faction in the NPC base form while the actor is loaded, then reports
    // what the base form and the loaded actor return immediately afterwards.
    struct RankProbe
    {
        std::string text;
    };
    void SetBaseRank(std::string a_npcRef, std::string a_factionEdid, int a_rank);
    [[nodiscard]] std::string LastRankProbe();

    // ---------------------------------------------------------------- S-16 crosshair target
    void InstallCrosshairWatcher();          // call after kDataLoaded
    struct CrosshairTarget
    {
        std::string name;
        std::string form;      // "Plugin.esp|0x000000" of the base object
        bool        isActor{ false };
        bool        isFollowerCandidate{ false };
        float       secondsAgo{ 0 };
    };
    [[nodiscard]] std::optional<CrosshairTarget> LastCrosshairTarget();
    [[nodiscard]] std::optional<CrosshairTarget> CurrentPickTarget();   // CrosshairPickData, read on demand (main thread)
    void QueryPickTarget();
    [[nodiscard]] std::optional<CrosshairTarget> LastPickQuery();

    // ---------------------------------------------------------------- S-13 generated records
    void GiveS13Book();                 // adds SWS_SpecimenBook to the player
    void SetS13Global(int a_index, float a_value);   // 0 = SWS_HelloChance, 1 = SWS_Flag
    [[nodiscard]] std::string S13Status();
}
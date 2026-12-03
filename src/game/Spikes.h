#pragma once

// Technical spikes for v0.2 (S-12, S-13, S-16). Developer tools only. S-11 became the real co-save (Warband).
namespace SW::Spikes
{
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

    // ---------------------------------------------------------------- S-21 / S-22 stations
    void StationHere();
    void StationPostTarget();
    void StationUnpostAll();
    void StationGoTo();
    void StationRefreshStatus();
    [[nodiscard]] std::string StationText();
    [[nodiscard]] std::string StationStatus();

    // ---------------------------------------------------------------- S-13 generated records
    // ---------------------------------------------------------------- S-31 / S-32 v0.31 probes
    void InstallDialogueProbes();      // call after kDataLoaded when devTools is on
    [[nodiscard]] std::string DialogueProbeText();
    void ClearDialogueProbes();
    void MarkDialogueProbe(std::string a_note);   // manual "I just did X" marker for probe scenarios

    void GiveS13Book();                 // adds SWS_SpecimenBook to the player
    void SetS13Global(int a_index, float a_value);   // 0 = SWS_HelloChance, 1 = SWS_Flag
    [[nodiscard]] std::string S13Status();
}
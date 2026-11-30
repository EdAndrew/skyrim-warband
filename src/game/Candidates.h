#pragma once

// Follower candidates (META-01) and the crosshair target (HR-05). Scans run on the main thread;
// the UI reads immutable snapshots.
namespace SW::Game::Candidates
{
    struct Candidate
    {
        std::string   form;      // "Plugin.esp|0x000800" of the base NPC (defining plugin)
        std::string   plugin;
        std::uint32_t localId{ 0 };
        std::string   name;      // display name in the current game language
        std::string   race;
        bool          female{ false };
        bool          unique{ false };
        bool          follower{ false };    // in PotentialFollowerFaction / CurrentFollowerFaction
        bool          modDefined{ false };  // defined by a plugin other than the base game / Creation Club
        bool          nearby{ false };      // loaded near the player at scan time
    };

    struct List
    {
        std::vector<Candidate> items;
        long long              scannedAtMs{ 0 };
    };

    // Unique named NPCs of playable races that are followers or come from mods. Excludes the player.
    void                                      RequestScan();  // UI thread, throttled; runs on the main thread
    [[nodiscard]] std::shared_ptr<const List> Get();

    // Last NPC under the crosshair (any NPC, also non-candidates).
    void                                           InstallCrosshair();
    [[nodiscard]] std::optional<Candidate>         LastTargeted(float* a_secondsAgo = nullptr);
}

#pragma once

// Developer tools used for technical spikes. Not part of the player-facing feature set.
namespace SW::DevTools
{
    enum class Action
    {
        Check,
        Add,
        Remove
    };

    // S-2: add / remove a loaded NPC to / from a faction defined in a plugin, then verify after save + load.
    struct FactionRequest
    {
        std::string  factionPlugin;
        RE::FormID   factionId{ 0 };
        std::string  npcPlugin;
        RE::FormID   npcId{ 0 };
        std::int8_t  rank{ 0 };
        Action       action{ Action::Check };
    };

    // Queues the request on the game's main thread (safe to call from the UI thread).
    void Submit(FactionRequest a_request);

    // Localized description of the latest result.
    [[nodiscard]] std::string DescribeLastResult();
}

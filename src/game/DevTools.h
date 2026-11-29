#pragma once

#include "domain/FormRef.h"

// Developer tools used for technical spikes. Not part of the player-facing feature set.
namespace SW::DevTools
{
    enum class Action
    {
        Check,
        AddActor,     // Actor::AddToFaction (spike S-2, stored in the save)
        RemoveActor,
        AddBase,      // TESNPC::factions (spike S-10, applied at runtime only)
        RemoveBase
    };

    struct FactionRequest
    {
        Domain::FormRef faction;
        Domain::FormRef npc;
        std::int8_t     rank{ 0 };
        Action          action{ Action::Check };
    };

    // Queues the request on the game's main thread (safe to call from the UI thread).
    void Submit(FactionRequest a_request);

    // Localized description of the latest result.
    [[nodiscard]] std::string DescribeLastResult();
}

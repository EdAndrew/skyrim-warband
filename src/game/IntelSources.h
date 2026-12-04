#pragma once

#include <memory>
#include <vector>

#include "domain/IntelProvider.h"

namespace SW::Game
{
    struct Model;
}

namespace SW::Game::IntelSources
{
    // Exactly nine Providers, in docs/18 4.2 order. Never null, never resized after first use.
    [[nodiscard]] const std::vector<std::unique_ptr<Domain::IntelProvider>>& All();

    // Main thread: every Provider whose IsAvailable() is true contributes facts.
    // A datasource with no readable game state stays silent; nothing is invented.
    [[nodiscard]] std::vector<Domain::IntelFact> Gather(const Model& a_model);

    // Calendar::GetDaysPassed, the unit used by IntelHistory::lastDays.
    [[nodiscard]] float Today();
}

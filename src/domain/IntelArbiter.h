#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "domain/IntelProvider.h"

namespace SW::Domain
{
    // P0..P3 arbitration with cooldown and "not in the last N briefings" filtering.
    // Deterministic for a given seed: the seed only rotates the order inside one priority band,
    // so tests (and the shipped build) never depend on a global RNG state.
    //   a_today: Calendar::GetDaysPassed, i.e. the same unit as IntelHistory::lastDays
    [[nodiscard]] std::vector<IntelFact> Select(std::vector<IntelFact> a_facts, const IntelHistory& a_history,
                                                float a_today, std::size_t a_max = 2, std::uint32_t a_seed = 0);

    // Call after a briefing was actually delivered, on the main thread, before saving the state.
    void Record(IntelHistory& a_history, const std::vector<IntelFact>& a_selected, float a_today);
}

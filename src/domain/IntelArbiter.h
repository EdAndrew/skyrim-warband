#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "domain/IntelProvider.h"

namespace SW::Domain
{
    // P0..P3 arbitration with cooldown and topic-level anti-repeat.
    // Hard rule: the lead topic of the last three briefings cannot come back (docs/18 5.3).
    // Then a deterministic weighted draw picks a PRIORITY BAND (P0 5, P1 4, P2 3, P3 1), and a
    // fact inside that band. Weighting the band rather than each fact stops five establishment
    // gaps from outvoting every other provider. Same seed -> same answer, no global RNG state.
    //   a_today: Calendar::GetDaysPassed, i.e. the same unit as IntelHistory::lastDays
    [[nodiscard]] std::vector<IntelFact> Select(std::vector<IntelFact> a_facts, const IntelHistory& a_history,
                                                float a_today, std::size_t a_max = 2, std::uint32_t a_seed = 0);

    // Call after a briefing was actually delivered, on the main thread, before saving the state.
    void Record(IntelHistory& a_history, const std::vector<IntelFact>& a_selected, float a_today);
}

#include "domain/IntelArbiter.h"

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace SW::Domain
{
    namespace
    {
        bool InRecent(const IntelHistory& a_history, std::string_view a_id)
        {
            return std::ranges::find(a_history.recent, std::string(a_id)) != a_history.recent.end();
        }
    }

    float IntelHistory::LastDay(std::string_view a_id) const
    {
        const auto it = std::ranges::find(lastDays, std::string(a_id), &std::pair<std::string, float>::first);
        return it == lastDays.end() ? -1.0f : it->second;
    }

    void IntelHistory::SetLastDay(std::string_view a_id, float a_day)
    {
        const auto it = std::ranges::find(lastDays, std::string(a_id), &std::pair<std::string, float>::first);
        if (it == lastDays.end()) {
            lastDays.emplace_back(a_id, a_day);
        } else {
            it->second = a_day;
        }
    }

    void IntelHistory::Push(std::string_view a_id)
    {
        recent.emplace_back(a_id);
        if (recent.size() > kRecentLimit) {
            recent.erase(recent.begin(), recent.begin() + static_cast<std::ptrdiff_t>(recent.size() - kRecentLimit));
        }
    }

    std::vector<IntelFact> Select(std::vector<IntelFact> a_facts, const IntelHistory& a_history,
                                  float a_today, std::size_t a_max, std::uint32_t a_seed)
    {
        if (a_max == 0) {
            return {};
        }

        // 1. Cooldown and "recently used" filtering. P0 is mandatory, so it ignores anti-repeat
        //    (but still honours an explicit cooldownDays).
        std::erase_if(a_facts, [&](const IntelFact& f) {
            if (f.id.empty() || f.templateKey.empty()) {
                return true;
            }
            if (f.cooldownDays > 0) {
                const float last = a_history.LastDay(f.id);
                if (last >= 0.0f && a_today >= last && a_today - last < static_cast<float>(f.cooldownDays)) {
                    return true;
                }
            }
            return f.priority > 0 && InRecent(a_history, f.id);
        });

        // 2. Stable order by priority then id; the seed rotates the START of each band instead of
        //    being folded into the sort key. Folding it into a hash kept nearby seeds (321..324)
        //    producing the same winner, which made the officer repeat one topic for 20 briefings.
        std::ranges::stable_sort(a_facts, [](const IntelFact& a, const IntelFact& b) {
            return a.priority != b.priority ? a.priority < b.priority : a.id < b.id;
        });

        // 3. Per-band quotas (docs/18 5.2): P0 all, P1 at most one, P2 one, P3 filler only.
        std::vector<IntelFact> out;
        const auto takeOne = [&](int a_band) {
            if (out.size() >= a_max) {
                return;
            }
            std::vector<const IntelFact*> band;
            for (const auto& f : a_facts) {
                if (f.priority == a_band) band.push_back(&f);
            }
            if (!band.empty()) {
                out.push_back(*band[a_seed % band.size()]);
            }
        };
        std::vector<const IntelFact*> urgent;
        for (const auto& f : a_facts) {
            if (f.priority == 0) urgent.push_back(&f);
        }
        for (std::size_t k = 0; k < urgent.size() && out.size() < a_max; ++k) {
            out.push_back(*urgent[(a_seed + k) % urgent.size()]);
        }
        takeOne(1);
        takeOne(2);
        if (out.empty()) {
            takeOne(3);
        }
        return out;
    }

    void Record(IntelHistory& a_history, const std::vector<IntelFact>& a_selected, float a_today)
    {
        for (const auto& f : a_selected) {
            a_history.Push(f.id);
            a_history.SetLastDay(f.id, a_today);
        }
        a_history.lastBriefing = a_today;
        ++a_history.briefings;
    }
}

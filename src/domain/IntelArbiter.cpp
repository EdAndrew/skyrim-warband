#include "domain/IntelArbiter.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <utility>

namespace SW::Domain
{
    namespace
    {
        // SplitMix32: a seed of 320 and a seed of 321 must not land in the same bucket just
        // because the sort key is stable. Same seed always produces the same briefings.
        std::uint32_t Next(std::uint32_t& a_state)
        {
            a_state += 0x9E3779B9u;
            std::uint32_t z = a_state;
            z = (z ^ (z >> 16)) * 0x7FEB352Du;
            z = (z ^ (z >> 15)) * 0x846CA68Bu;
            return z ^ (z >> 16);
        }

        constexpr std::array<int, 4> kBandWeight{ 5, 4, 3, 1 };   // P0..P3

        int BandOf(const IntelFact& a_fact)
        {
            return std::clamp(a_fact.priority, 0, 3);
        }

        // The second fact in one briefing should not come from the same band as the lead:
        // otherwise three P0 gaps still crowd out the other providers in a single answer.
        int WeightOf(int a_band, int a_leadBand)
        {
            const int base = kBandWeight[static_cast<std::size_t>(a_band)];
            return a_band == a_leadBand ? std::max(1, base / 3) : base;
        }

        bool InRecent(const IntelHistory& a_history, std::string_view a_id)
        {
            return std::ranges::find(a_history.recent, std::string(a_id)) != a_history.recent.end();
        }

        // Lower tier = better. Topic memory wins over exact-id memory: a provider that was
        // quoted twelve briefings ago may be quoted again, but a remembered topic is only a
        // fallback. Tier 4 is reserved for the immediately previous lead, which must never
        // repeat while any other topic exists; tier 2/3 cover the remaining remembered topics.
        int RecencyTier(const IntelFact& a_fact, const IntelHistory& a_history)
        {
            const int  topic   = static_cast<int>(TopicOf(a_fact));
            const bool inTopic = std::ranges::find(a_history.recentTopics, topic) != a_history.recentTopics.end();
            const bool inRecent = InRecent(a_history, a_fact.id);
            if (!inTopic) return inRecent ? 1 : 0;
            // Never replay the immediately previous lead while another topic exists. In a
            // two-topic world the 3-slot ring becomes [A,B,A], where front() is ALSO the newest
            // entry; allowing it is what produced A,B,A,A (M-1).
            if (!a_history.recentTopics.empty() && a_history.recentTopics.back() == topic) return 4;
            // Oldest first; any other non-newest remembered topic is equally acceptable.
            return inRecent ? 3 : 2;
        }
    }

    IntelTopic TopicOf(const IntelFact& a_fact)
    {
        static constexpr std::pair<std::string_view, IntelTopic> kMap[]{
            { "intel.place.",      IntelTopic::Place     },
            { "intel.bounty.",     IntelTopic::Bounty    },
            { "intel.weather.",    IntelTopic::Weather   },
            { "intel.civilwar.",   IntelTopic::CivilWar  },
            { "intel.history.",    IntelTopic::History   },
            { "intel.station.",    IntelTopic::Station   },
            { "intel.recruit.",    IntelTopic::Recruit   },
            { "intel.mainquest.",  IntelTopic::MainQuest },
            { "intel.sidequest.",  IntelTopic::SideQuest },
            { "intel.roster.",     IntelTopic::Roster    },
        };
        for (const auto& [prefix, topic] : kMap) {
            if (a_fact.id.starts_with(prefix)) return topic;
        }
        return IntelTopic::None;
    }

    int PersonaIndexOf(std::string_view a_identityFaction)
    {
        static constexpr std::pair<std::string_view, int> kPersonas[]{
            { "SW_ID_Serana",     1  },
            { "SW_ID_Recorder",   2  },
            { "SW_ID_Aniya",      3  },
            { "SW_ID_Sofia",      4  },
            { "SW_ID_Ashe",       5  },
            { "SW_ID_Lydia",      6  },
            { "SW_ID_Neisa",      7  },
            { "SW_ID_Aphrodelyn", 8  },
            { "SW_ID_Onean",      9  },
            { "SW_ID_Auri",       10 },
            { "SW_ID_Altair",     11 },
            { "SW_ID_Yuki",       12 },
        };
        for (const auto& [prefix, persona] : kPersonas) {
            if (a_identityFaction.starts_with(prefix)) return persona;
        }
        return 0;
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

    void IntelHistory::PushTopic(IntelTopic a_topic)
    {
        recentTopics.emplace_back(static_cast<int>(a_topic));
        if (recentTopics.size() > kTopicLimit) {
            recentTopics.erase(recentTopics.begin(),
                               recentTopics.begin() + static_cast<std::ptrdiff_t>(recentTopics.size() - kTopicLimit));
        }
    }

    std::vector<IntelFact> Select(std::vector<IntelFact> a_facts, const IntelHistory& a_history,
                                  float a_today, std::size_t a_max, std::uint32_t a_seed)
    {
        if (a_max == 0) {
            return {};
        }

        // 1. Malformed facts and game-day cooldowns are always filtered, P0 included.
        std::erase_if(a_facts, [&](const IntelFact& f) {
            if (f.id.empty() || f.templateKey.empty() || TopicOf(f) == IntelTopic::None) return true;
            if (f.cooldownDays <= 0) return false;
            const float last = a_history.LastDay(f.id);
            return last >= 0.0f && a_today >= last && a_today - last < static_cast<float>(f.cooldownDays);
        });
        std::ranges::stable_sort(a_facts, {}, &IntelFact::id);

        std::uint32_t          rng         = a_seed ^ 0x9E3779B9u;
        std::vector<IntelFact> out;
        int                    leadBand = -1;

        for (std::size_t slot = 0; slot < a_max && !a_facts.empty(); ++slot) {
            // 2. Anti-repeat first: take the best available recency tier, never a worse one
            //    while a better one exists. This is what makes the three-briefing rule a hard
            //    constraint instead of a tie-breaker.
            int best = 5;
            for (const auto& f : a_facts) best = std::min(best, RecencyTier(f, a_history));

            std::vector<const IntelFact*> eligible;
            for (const auto& f : a_facts) {
                if (RecencyTier(f, a_history) == best) eligible.push_back(&f);
            }

            // 3. Weighted draw over priority BANDS (not over facts: five roster gaps are one P0
            //    band, not five votes), then uniform inside the band.
            std::array<int, 4> weights{};
            int                total = 0;
            for (const auto* f : eligible) {
                const int band = BandOf(*f);
                if (weights[static_cast<std::size_t>(band)] == 0) {
                    weights[static_cast<std::size_t>(band)] = WeightOf(band, leadBand);
                    total += weights[static_cast<std::size_t>(band)];
                }
            }
            if (total == 0) break;

            auto ticket = Next(rng) % static_cast<std::uint32_t>(total);
            int  band   = 0;
            for (; band < 4; ++band) {
                const int w = weights[static_cast<std::size_t>(band)];
                if (ticket < static_cast<std::uint32_t>(w)) break;
                ticket -= static_cast<std::uint32_t>(w);
            }

            std::vector<const IntelFact*> inBand;
            for (const auto* f : eligible) {
                if (BandOf(*f) == band) inBand.push_back(f);
            }
            const auto* chosen = inBand[Next(rng) % inBand.size()];
            out.push_back(*chosen);
            leadBand = band;

            // One topic per briefing, so two slots can never show the same category.
            const auto topic = TopicOf(*chosen);
            std::erase_if(a_facts, [&](const IntelFact& f) {
                return f.id == chosen->id || TopicOf(f) == topic;
            });
            // The second slot should bring in a genuinely fresh topic when one exists; only
            // fall back to remembered topics when the game currently has no fresh topic left.
            if (out.size() == 1) {
                std::vector<IntelFact> fresh;
                for (const auto& f : a_facts) {
                    if (RecencyTier(f, a_history) <= 1) fresh.push_back(f);
                }
                if (!fresh.empty()) a_facts = std::move(fresh);
            }
        }
        return out;
    }

    void Record(IntelHistory& a_history, const std::vector<IntelFact>& a_selected, float a_today)
    {
        for (const auto& f : a_selected) {
            a_history.Push(f.id);
            a_history.SetLastDay(f.id, a_today);
        }
        if (!a_selected.empty()) {
            a_history.PushTopic(TopicOf(a_selected.front()));   // the topic ESP layer 2 played
        }
        a_history.lastBriefing = a_today;
        ++a_history.briefings;
    }
}

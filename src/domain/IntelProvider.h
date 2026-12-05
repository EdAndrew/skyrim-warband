#pragma once

// 0.3.2 intelligence officer: domain contracts for the nine Providers and the dialogue arbiter.
// This header is pure C++ on purpose - the unit-test target only links src/domain + src/data,
// so the game-side Model is forward declared and never dereferenced here.

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace SW::Game
{
    struct Model;
}

namespace SW::Domain
{
    // One candidate line of intelligence. The text itself never lives in C++: templateKey is
    // resolved through L10n::Format with args, so the zh-CN translation mod can override it.
    struct IntelFact
    {
        std::string                                      id;           // stable, used for cooldown / anti-repeat
        std::string                                      templateKey;  // ui.json key
        int                                              priority{ 3 };     // 0..3 = P0..P3
        int                                              cooldownDays{ 0 };  // game-day cooldown
        std::vector<std::pair<std::string, std::string>> args;
    };

    // Topic tag shared by the anti-repeat memory and the ESP selector global. The numbers are the
    // SW_IntelSelect values read by the conditioned INFOs in esp/src/plugin.json.
    enum class IntelTopic : int
    {
        None      = 0,
        Place     = 1,
        Bounty    = 2,
        Weather   = 3,
        CivilWar  = 4,
        History   = 5,
        Station   = 6,
        Recruit   = 7,
        MainQuest = 8,
        SideQuest = 9,
        Roster    = 10,
    };

    [[nodiscard]] IntelTopic TopicOf(const IntelFact& a_fact);

    // Stable SW_IntelPersona value for a member's identityFaction (0 = generic fallback).
    // The numbers are shared with the conditioned ESP INFOs in esp/src/plugin.json.
    [[nodiscard]] int PersonaIndexOf(std::string_view a_identityFaction);

    class IntelProvider
    {
    public:
        virtual ~IntelProvider() = default;
        [[nodiscard]] virtual std::string_view Id() const = 0;
        [[nodiscard]] virtual bool IsAvailable(const Game::Model& a_model) const = 0;
        virtual void Collect(const Game::Model& a_model, std::vector<IntelFact>& a_out) const = 0;
    };

    // Optional co-save state (docs/18 5.4, option A: no schema bump). Older saves decode to all defaults.
    struct IntelHistory
    {
        static constexpr std::size_t kRecentLimit = 12;
        static constexpr std::size_t kTopicLimit  = 3;   // "three briefings in a row, no repeat"

        std::vector<std::string>                   recent;       // fact ids, oldest first
        std::vector<std::pair<std::string, float>> lastDays;     // fact id -> game day last used
        std::vector<int>                           recentTopics; // IntelTopic of each briefing's lead fact, oldest first
        float                                     lastBriefing{ -1.0f };
        int                                       briefings{ 0 };

        [[nodiscard]] float LastDay(std::string_view a_id) const;   // -1 when never used
        void                SetLastDay(std::string_view a_id, float a_day);
        void                Push(std::string_view a_id);            // ring buffer, kRecentLimit entries
        void                PushTopic(IntelTopic a_topic);          // ring buffer, kTopicLimit entries

        friend bool operator==(const IntelHistory&, const IntelHistory&) = default;
    };
}

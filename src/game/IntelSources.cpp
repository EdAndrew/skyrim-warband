#include "game/IntelSources.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include "domain/Names.h"
#include "domain/State.h"
#include "game/Candidates.h"
#include "game/StationSync.h"
#include "game/Text.h"
#include "game/Warband.h"
#include "l10n/Localization.h"

// Nine intelligence Providers (docs/18 4.2). Every Collect() only reports a value that was read
// from the game or from the co-save in this same call. When a datasource is not readable,
// IsAvailable() is false and the Provider stays silent - never a fabricated place, bounty, stage
// or headcount. In-game constraints from docs/19 6.1 / 6.4 are called out at each use.
namespace SW::Game::IntelSources
{
    namespace
    {
        using Domain::IntelFact;
        using Domain::IntelProvider;

        // Same worldspace as the player and within roughly 1.7 km (Skyrim units / 70 ~ metres).
        // 20k (~280 m) filtered out nearly every real nearby marker; 120k still excludes the
        // S-35 outlier at dist=179093 (Hermaeus Mora's altar in another worldspace).
        constexpr double kMaxPlaceDistance = 120000.0;
        constexpr double kUnitsPerStep     = 70.0;

        IntelFact Fact(std::string a_id, std::string a_key, int a_priority, int a_cooldown = 0)
        {
            IntelFact f;
            f.id = std::move(a_id);
            f.templateKey = std::move(a_key);
            f.priority = a_priority;
            f.cooldownDays = a_cooldown;
            return f;
        }

        void Arg(IntelFact& a_fact, std::string a_key, std::string a_value)
        {
            a_fact.args.emplace_back(std::move(a_key), std::move(a_value));
        }

        std::string T(std::string_view a_key)
        {
            const char* text = L10n::T(a_key);
            return text ? text : std::string(a_key);
        }

        // S-34: IsRunning() is 1 for every quest (including stage=0 / enabled=0), so active means
        // enabled && stage > 0 && !completed. EditorIDs are read from the same table the probe used.
        std::vector<RE::TESQuest*> ActiveQuests(std::string_view a_prefix)
        {
            std::vector<RE::TESQuest*> out;
            auto*                      data = RE::TESDataHandler::GetSingleton();
            if (!data) {
                return out;
            }
            for (auto* quest : data->GetFormArray<RE::TESQuest>()) {
                if (!quest) continue;
                const char* edid = quest->GetFormEditorID();
                if (!edid || !*edid || !std::string_view(edid).starts_with(a_prefix)) continue;
                if (!quest->IsEnabled() || quest->GetCurrentStageID() == 0 || quest->IsCompleted()) continue;
                out.push_back(quest);
            }
            return out;
        }

        bool QuestsAvailable(std::string_view a_prefix)
        {
            return !ActiveQuests(a_prefix).empty();
        }

        void CollectQuests(std::string_view a_prefix, const char* a_key, std::string_view a_idPrefix,
                           std::vector<IntelFact>& a_out)
        {
            for (auto* quest : ActiveQuests(a_prefix)) {
                const char* edid = quest->GetFormEditorID();
                // Stable id: the stage is mutable, so putting it in the key would reset cooldown
                // every time the quest advances. The stage remains available through EDID lookups.
                auto        f = Fact(std::format("{}.{}", a_idPrefix, edid ? edid : "?"), a_key, 2, 3);
                a_out.push_back(std::move(f));
            }
        }

        // ------------------------------------------------------------------ 1. undiscovered place
        class PlaceProvider final : public IntelProvider
        {
        public:
            [[nodiscard]] std::string_view Id() const override { return "intel.place"; }

            [[nodiscard]] bool IsAvailable(const Model&) const override
            {
                auto* player = RE::PlayerCharacter::GetSingleton();
                // Indoor cells have no usable map markers (docs/19 6.4): stay silent rather than
                // reporting an invented place.
                return player && player->GetWorldspace() && RE::TES::GetSingleton();
            }

            void Collect(const Model&, std::vector<IntelFact>& a_out) const override
            {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* tes = RE::TES::GetSingleton();
                if (!player || !tes) return;
                auto* world = player->GetWorldspace();
                if (!world) return;
                const auto pos = player->GetPosition();

                struct Candidate
                {
                    std::string name;
                    double      dist2{ 0.0 };
                    double      dx{ 0.0 }, dy{ 0.0 };
                };
                std::vector<Candidate> found;
                tes->ForEachReference([&](RE::TESObjectREFR* refr) {
                    if (!refr || refr->GetWorldspace() != world) return RE::BSContainer::ForEachResult::kContinue;
                    auto* extra = refr->extraList.GetByType<RE::ExtraMapMarker>();
                    if (!extra || !extra->mapData) return RE::BSContainer::ForEachResult::kContinue;
                    if (extra->mapData->flags.any(RE::MapMarkerData::Flag::kVisible)) {
                        return RE::BSContainer::ForEachResult::kContinue;   // already discovered
                    }
                    const auto  p = refr->GetPosition();
                    const double dx = p.x - pos.x, dy = p.y - pos.y, dz = p.z - pos.z;
                    const double dist2 = dx * dx + dy * dy + dz * dz;
                    if (dist2 > kMaxPlaceDistance * kMaxPlaceDistance) return RE::BSContainer::ForEachResult::kContinue;
                    const char* n = extra->mapData->locationName.GetFullName();
                    std::string name = (n && *n) ? n : "";
                    if (name.empty()) {
                        if (const char* d = refr->GetDisplayFullName(); d && *d) name = d;
                    }
                    if (name.empty()) return RE::BSContainer::ForEachResult::kContinue;
                    found.push_back({ std::move(name), dist2, dx, dy });
                    return RE::BSContainer::ForEachResult::kContinue;
                });
                if (found.empty()) return;
                std::ranges::sort(found, {}, &Candidate::dist2);
                for (const auto& c : found | std::views::take(3)) {
                    const double dist = std::sqrt(c.dist2);
                    const auto   dirKey = std::abs(c.dx) >= std::abs(c.dy)
                        ? (c.dx >= 0 ? "intel.dir.east" : "intel.dir.west")
                        : (c.dy >= 0 ? "intel.dir.north" : "intel.dir.south");
                    auto f = Fact("intel.place." + c.name, "intel.place.near", 2, 2);
                    Arg(f, "name", c.name);
                    Arg(f, "direction", T(dirKey));
                    Arg(f, "distance", std::format("{:.0f}", dist / kUnitsPerStep));
                    a_out.push_back(std::move(f));
                }
            }
        };

        // ------------------------------------------------------------------ 2. bounty / crime gold
        class BountyProvider final : public IntelProvider
        {
        public:
            [[nodiscard]] std::string_view Id() const override { return "intel.bounty"; }
            [[nodiscard]] bool IsAvailable(const Model&) const override
            {
                return RE::PlayerCharacter::GetSingleton() && RE::TESDataHandler::GetSingleton();
            }

            void Collect(const Model&, std::vector<IntelFact>& a_out) const override
            {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* data = RE::TESDataHandler::GetSingleton();
                if (!player || !data) return;
                for (auto* faction : data->GetFormArray<RE::TESFaction>()) {
                    if (!faction) continue;
                    const std::uint32_t gold = player->GetViolentCrimeGoldValue(faction) +
                                               player->GetNonViolentCrimeGoldValue(faction);
                    if (gold == 0) continue;
                    const char* name = faction->GetName();
                    const std::string hold = (name && *name) ? name : (faction->GetFormEditorID() ? faction->GetFormEditorID() : "?");
                    auto f = Fact("intel.bounty." + hold, "intel.bounty.hold", 1, 1);
                    Arg(f, "hold", hold);
                    Arg(f, "gold", std::to_string(gold));
                    a_out.push_back(std::move(f));
                }
            }
        };

        // ------------------------------------------------------------------ 3. weather / time of day
        class WeatherProvider final : public IntelProvider
        {
        public:
            [[nodiscard]] std::string_view Id() const override { return "intel.weather"; }
            [[nodiscard]] bool IsAvailable(const Model&) const override
            {
                auto* sky = RE::Sky::GetSingleton();
                return sky && sky->currentWeather && sky->mode != RE::Sky::Mode::kInterior;
            }

            void Collect(const Model&, std::vector<IntelFact>& a_out) const override
            {
                auto* sky = RE::Sky::GetSingleton();
                if (!sky || !sky->currentWeather) return;
                const auto& flags = sky->currentWeather->data.flags;
                using Flag = RE::TESWeather::WeatherDataFlag;
                std::string kind = "clear";
                if (flags.any(Flag::kSnow)) kind = "snow";
                else if (flags.any(Flag::kRainy)) kind = "rain";
                else if (flags.any(Flag::kCloudy)) kind = "cloudy";

                auto* calendar = RE::Calendar::GetSingleton();
                const float hour = calendar ? calendar->GetHour() : 12.0f;
                const bool  night = hour < 6.0f || hour >= 20.0f;
                auto f = Fact(std::format("intel.weather.{}.{}", kind, night ? "night" : "day"),
                              "intel.weather." + kind, 3, 1);
                Arg(f, "time", T(night ? "intel.time.night" : "intel.time.day"));
                a_out.push_back(std::move(f));
            }
        };

        // ------------------------------------------------------------------ 4. civil war
        class CivilWarProvider final : public IntelProvider
        {
        public:
            [[nodiscard]] std::string_view Id() const override { return "intel.civilwar"; }
            [[nodiscard]] bool IsAvailable(const Model&) const override { return QuestsAvailable("CW"); }
            void Collect(const Model&, std::vector<IntelFact>& a_out) const override
            {
                CollectQuests("CW", "intel.civilwar.active", "intel.civilwar", a_out);
            }
        };

        // ------------------------------------------------------------------ 5. recent warband order
        class HistoryProvider final : public IntelProvider
        {
        public:
            [[nodiscard]] std::string_view Id() const override { return "intel.history"; }
            [[nodiscard]] bool IsAvailable(const Model& a_model) const override
            {
                return a_model.hasState && !a_model.state.orders.empty();
            }

            void Collect(const Model& a_model, std::vector<IntelFact>& a_out) const override
            {
                const auto& orders = a_model.state.orders;
                for (auto it = orders.rbegin(); it != orders.rend(); ++it) {
                    if (it->status != Domain::OrderStatus::InForce) continue;
                    const std::string kind(Domain::Names::ToName(it->kind));
                    auto f = Fact(std::format("intel.history.{}.{}", kind, it->number), "intel.history.recent", 3, 3);
                    const std::string text = T("intel.history.kind." + kind);
                    Arg(f, "what", text.starts_with("intel.") ? T("intel.history.kind.other") : text);
                    a_out.push_back(std::move(f));
                    return;
                }
            }
        };

        // ------------------------------------------------------------------ 6. station status
        class StationProvider final : public IntelProvider
        {
        public:
            [[nodiscard]] std::string_view Id() const override { return "intel.station"; }
            [[nodiscard]] bool IsAvailable(const Model& a_model) const override
            {
                return a_model.hasState;   // establishment gaps exist even before any station is placed
            }

            void Collect(const Model& a_model, std::vector<IntelFact>& a_out) const override
            {
                // docs/18 4.2: "establishment gap" is not a tenth Provider; it belongs here with
                // the warband's own status report. PostSystem::OwnCountOf is 0.3.1 data, so this is
                // the cheapest real fact we have (P0, no fabricated values).
                for (const auto& unit : a_model.roster.units) {
                    const auto count = a_model.posts.OwnCountOf(unit.id);
                    if (count.total <= count.filled) continue;
                    const std::string name = Text::IsChinese() && !unit.nameZh.empty() ? unit.nameZh : unit.name;
                    auto f = Fact("intel.roster.gap." + unit.id, "intel.roster.gap", 0, 2);
                    Arg(f, "unit", name);
                    Arg(f, "missing", std::to_string(count.total - count.filled));
                    Arg(f, "filled", std::to_string(count.filled));
                    Arg(f, "total", std::to_string(count.total));
                    a_out.push_back(std::move(f));
                }
                for (const auto& st : a_model.state.stations) {
                    if (st.markerFormId == 0 || !StationSync::Describe(st.markerFormId)) {
                        auto f = Fact("intel.station.lost." + st.id, "intel.station.markerLost", 0, 2);
                        Arg(f, "name", st.name);
                        a_out.push_back(std::move(f));
                        continue;
                    }
                    int posted = 0;
                    for (const auto& [member, id] : a_model.state.memberStations) {
                        if (id != st.id) continue;
                        if (const auto* ms = a_model.state.FindMember(member);
                            ms && ms->status == Domain::MemberStatus::Active) {
                            ++posted;
                        }
                    }
                    int present = 0;
                    for (int i = 0; i < StationSync::SlotCount(); ++i) {
                        const auto slot = StationSync::Slot(i);
                        if (slot.actor && slot.marker && slot.marker->GetFormID() == st.markerFormId) ++present;
                    }
                    if (posted > 0 && present == 0) {
                        auto f = Fact("intel.station.gap." + st.id, "intel.station.gap", 0, 2);
                        Arg(f, "name", st.name);
                        a_out.push_back(std::move(f));
                        continue;
                    }
                    auto f = Fact("intel.station.headcount." + st.id, "intel.station.headcount", 2, 2);
                    Arg(f, "name", st.name);
                    Arg(f, "posted", std::to_string(posted));
                    Arg(f, "present", std::to_string(present));
                    a_out.push_back(std::move(f));
                }
            }
        };

        // ------------------------------------------------------------------ 7. recruit suggestion
        class RecruitProvider final : public IntelProvider
        {
        public:
            [[nodiscard]] std::string_view Id() const override { return "intel.recruit"; }
            [[nodiscard]] bool IsAvailable(const Model&) const override { return Candidates::Get() != nullptr; }

            void Collect(const Model& a_model, std::vector<IntelFact>& a_out) const override
            {
                const auto list = Candidates::Get();
                if (!list) return;
                for (const auto& c : list->items) {
                    if (!c.follower || !c.nearby || c.name.empty()) continue;
                    bool known = false;
                    for (const auto& m : a_model.roster.members) {
                        for (const auto& f : m.forms) {
                            if (f.ToString() == c.form) { known = true; break; }
                        }
                        if (known) break;
                    }
                    if (known) continue;
                    auto f = Fact("intel.recruit." + c.form, "intel.recruit.suggest", 1, 2);
                    Arg(f, "name", c.name);
                    a_out.push_back(std::move(f));
                }
            }
        };

        // ------------------------------------------------------------------ 8. main quest
        class MainQuestProvider final : public IntelProvider
        {
        public:
            [[nodiscard]] std::string_view Id() const override { return "intel.mainquest"; }
            [[nodiscard]] bool IsAvailable(const Model&) const override { return QuestsAvailable("MQ"); }
            void Collect(const Model&, std::vector<IntelFact>& a_out) const override
            {
                CollectQuests("MQ", "intel.mainquest.active", "intel.mainquest", a_out);
            }
        };

        // ------------------------------------------------------------------ 9. faction side quests
        class SideQuestProvider final : public IntelProvider
        {
        public:
            [[nodiscard]] std::string_view Id() const override { return "intel.sidequest"; }
            [[nodiscard]] bool IsAvailable(const Model&) const override
            {
                for (const auto prefix : { "C0", "MG", "TG", "DB" }) {
                    if (QuestsAvailable(prefix)) return true;
                }
                return false;
            }
            void Collect(const Model&, std::vector<IntelFact>& a_out) const override
            {
                for (const auto prefix : { "C0", "MG", "TG", "DB" }) {
                    CollectQuests(prefix, "intel.sidequest.active", "intel.sidequest", a_out);
                }
            }
        };
    }

    const std::vector<std::unique_ptr<Domain::IntelProvider>>& All()
    {
        static const std::vector<std::unique_ptr<Domain::IntelProvider>> providers = [] {
            std::vector<std::unique_ptr<Domain::IntelProvider>> v;
            v.emplace_back(std::make_unique<PlaceProvider>());
            v.emplace_back(std::make_unique<BountyProvider>());
            v.emplace_back(std::make_unique<WeatherProvider>());
            v.emplace_back(std::make_unique<CivilWarProvider>());
            v.emplace_back(std::make_unique<HistoryProvider>());
            v.emplace_back(std::make_unique<StationProvider>());
            v.emplace_back(std::make_unique<RecruitProvider>());
            v.emplace_back(std::make_unique<MainQuestProvider>());
            v.emplace_back(std::make_unique<SideQuestProvider>());
            return v;
        }();
        return providers;
    }

    std::vector<Domain::IntelFact> Gather(const Model& a_model)
    {
        std::vector<Domain::IntelFact> facts;
        int                            available = 0;
        for (const auto& provider : All()) {
            if (!provider->IsAvailable(a_model)) continue;
            ++available;
            provider->Collect(a_model, facts);
        }
        logger::info("IntelSources: {}/9 providers available, {} fact(s)", available, facts.size());
        for (const auto& f : facts) {
            logger::debug("IntelSources:   P{} {} ({})", f.priority, f.id, f.templateKey);
        }
        return facts;
    }

    float Today()
    {
        auto* calendar = RE::Calendar::GetSingleton();
        return calendar ? calendar->GetDaysPassed() : 0.0f;
    }
}

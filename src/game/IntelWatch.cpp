#include "game/IntelWatch.h"

#include <chrono>
#include <format>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/Json.h"
#include "core/Paths.h"
#include "domain/FormRef.h"
#include "domain/IntelArbiter.h"
#include "domain/IntelProvider.h"
#include "game/FormLookup.h"
#include "game/IntelSources.h"
#include "game/Warband.h"
#include "l10n/Localization.h"

// docs/18 3.3 / 5.1: the DLL never rewrites engine text. It only decides WHICH line plays, by
// writing the SW_IntelSelect global that the generated ESP uses as an INFO condition; the actual
// subtitles live in the ESP's localized STRINGS. The concrete intelligence (numbers, names) is
// additionally shown through the 0.3.1 HUD path. This is the "dialogue pool + localized template
// keys" design, and avoids the engine's subtitle caches entirely (no hooks, no runtime patches).
namespace SW::Game::IntelWatch
{
    namespace
    {
        constexpr std::string_view kInfoPrefix = "INFO:SW_Intel";
        constexpr auto             kRepeatGuard = std::chrono::seconds(2);
        constexpr auto             kPrepareGuard = std::chrono::seconds(3);

        // Written once in Install(), read-only afterwards.
        std::unordered_map<std::string, RE::FormID> intelInfos;
        RE::FormID                                  entryInfo{ 0 };

        // Main thread only (all work is queued through SKSE's task interface).
        std::vector<Domain::IntelFact>        pending;
        std::string                           lastBriefing;
        std::chrono::steady_clock::time_point lastCommit{};
        std::chrono::steady_clock::time_point lastPrepare{};

        std::unordered_map<std::string, RE::FormID> ResolveIntelInfos()
        {
            std::unordered_map<std::string, RE::FormID> out;
            const auto forms = Json::Read(Paths::DataDir() / "esp_forms.json");
            if (!forms || !forms->contains("forms")) {
                logger::error("IntelWatch: esp_forms.json missing");
                return out;
            }
            const auto plugin = forms->value("plugin", std::string{ "SkyrimWarband.esp" });
            for (const auto& [edid, idText] : (*forms)["forms"].items()) {
                if (!edid.starts_with(kInfoPrefix) || !idText.is_string()) continue;
                const auto colon = edid.rfind(':');
                if (colon == std::string::npos) continue;
                const auto ref = Domain::FormRef::Parse(plugin + "|" + idText.get<std::string>());
                LookupError error{};
                if (auto* info = ref ? Lookup<RE::TESTopicInfo>(*ref, error) : nullptr) {
                    out.emplace(edid.substr(colon + 1), info->GetFormID());
                } else {
                    logger::warn("IntelWatch: {} lookup failed ({})", edid, ToString(error));
                }
            }
            return out;
        }

        // The ESP has one conditioned INFO per category (SW_IntelL2), selected by GetGlobalValue.
        // Category numbers match the intel.cat.* responses in esp/src/plugin.json.
        int CategoryOf(const Domain::IntelFact& a_fact)
        {
            static constexpr std::pair<std::string_view, int> kMap[]{
                { "intel.place.", 1 }, { "intel.bounty.", 2 },     { "intel.weather.", 3 },
                { "intel.civilwar.", 4 }, { "intel.history.", 5 },  { "intel.station.", 6 },
                { "intel.recruit.", 7 }, { "intel.mainquest.", 8 }, { "intel.sidequest.", 9 },
            };
            for (const auto& [prefix, category] : kMap) {
                if (a_fact.id.starts_with(prefix)) return category;
            }
            return 0;
        }

        void WriteSelection(int a_category)
        {
            auto* glob = RE::TESForm::LookupByEditorID<RE::TESGlobal>("SW_IntelSelect");
            if (!glob) {
                logger::warn("IntelWatch: SW_IntelSelect global missing");
                return;
            }
            glob->value = static_cast<float>(a_category);
        }

        struct Pool
        {
            std::vector<std::string> greeting{ "intel.greet.short", "intel.greet.long" };
            std::vector<std::string> context{ "intel.context.default", "intel.context.quiet" };
            std::vector<std::string> persona{ "intel.persona.generic" };
            std::vector<std::string> summary{ "intel.summary.default" };
            std::vector<std::string> empty{ "intel.intel.empty" };
        };

        Pool LoadPool()
        {
            Pool pool;
            const auto doc = Json::Read(Paths::DataDir() / "intel_pool.json");
            if (!doc) return pool;
            const auto layer = [&](const char* a_name, std::vector<std::string>& a_out) {
                if (!doc->contains(a_name) || !(*doc)[a_name].is_array()) return;
                std::vector<std::string> keys;
                for (const auto& k : (*doc)[a_name]) {
                    if (k.is_string()) keys.push_back(k.get<std::string>());
                }
                if (!keys.empty()) a_out = std::move(keys);
            };
            layer("greeting", pool.greeting);
            layer("context", pool.context);
            layer("persona", pool.persona);
            layer("summary", pool.summary);
            layer("empty", pool.empty);
            return pool;
        }

        std::string Pick(const std::vector<std::string>& a_keys, std::uint32_t a_seed)
        {
            return a_keys.empty() ? std::string{} : a_keys[a_seed % a_keys.size()];
        }

        std::string T(std::string_view a_key)
        {
            const char* text = L10n::T(a_key);
            return text ? text : std::string(a_key);
        }

        // Post not Person: the persona follows whoever currently holds intel.head, not a hardcoded name.
        std::string PersonaKey(const Model& a_model)
        {
            const auto holders = a_model.posts.HoldersOf("intel.head");
            if (holders.empty()) return "intel.persona.generic";
            if (const auto* member = a_model.roster.FindMember(holders.front()->member)) {
                const auto& id = member->identityFaction;
                if (id.find("Sofia") != std::string::npos) return "intel.persona.sofia";
                if (id.find("Ashe") != std::string::npos) return "intel.persona.ashe";
            }
            return "intel.persona.generic";
        }

        void Prepare()
        {
            const auto model = Warband::Get().GetModel();
            if (!model) return;
            const float today = IntelSources::Today();
            const auto& history = model->state.intelHistory;
            const auto  seed = static_cast<std::uint32_t>(history.briefings * 31 + static_cast<int>(today * 7.0f));

            auto facts = IntelSources::Gather(*model);
            auto selected = Domain::Select(facts, history, today, 2, seed);
            pending = selected;
            const int category = selected.empty() ? 0 : CategoryOf(selected.front());

            const auto  pool = LoadPool();
            const float since = history.lastBriefing >= 0.0f ? today - history.lastBriefing : 0.0f;
            const auto  calendar = RE::Calendar::GetSingleton();
            const float hour = calendar ? calendar->GetHour() : 12.0f;
            const std::string time = T(hour < 6.0f || hour >= 20.0f ? "intel.time.night" : "intel.time.day");

            std::string briefing;
            for (const auto& f : selected) {
                if (!briefing.empty()) briefing += "  ";
                briefing += L10n::Format(f.templateKey, f.args);
            }
            if (briefing.empty()) briefing = T(Pick(pool.empty, seed));
            lastBriefing = briefing;

            logger::info("IntelWatch: briefing prepared ({} fact(s), seed {}, category {}) [1] {} | [2] {} | [3] {} | [4] {} | [5] {}",
                         selected.size(), seed, category,
                         T(since >= 3.0f ? "intel.greet.long" : Pick(pool.greeting, seed)), briefing,
                         L10n::Format(Pick(pool.context, seed), { { "time", time } }),
                         T(PersonaKey(*model)), T(Pick(pool.summary, seed)));
        }

        void Commit();   // defined below

        // Any INFO event arms the next briefing. The ESP condition is evaluated when layer 2 plays,
        // which is well after these events, so writing the global here is in time.
        void PrepareThrottled()
        {
            const auto now = std::chrono::steady_clock::now();
            if (now - lastPrepare < kPrepareGuard) return;
            lastPrepare = now;
            Prepare();
        }

        void OnIntelTopicBegin()
        {
            Prepare();
            // Write the selector ONLY here. An earlier PrepareThrottled() used to overwrite the
            // global between the entry INFO and layer 2, so the conditioned subtitle showed the
            // wrong category. Layer 2 plays 1-2 s later, so writing at entry time is in time.
            lastPrepare = std::chrono::steady_clock::now();   // suppress PrepareThrottled during the chain
            const int category = pending.empty() ? 0 : CategoryOf(pending.front());
            WriteSelection(category);
            logger::info("IntelWatch: selection {}", category);
            if (!lastBriefing.empty()) {
                RE::SendHUDMessage::ShowHUDMessage(lastBriefing.c_str(), nullptr, false);
            }
            Commit();
        }

        void Commit()
        {
            const auto now = std::chrono::steady_clock::now();
            if (now - lastCommit < kRepeatGuard) return;   // one selection can raise several events
            lastCommit = now;
            const auto model = Warband::Get().GetModel();
            if (!model) return;
            auto history = model->state.intelHistory;
            Domain::Record(history, pending, IntelSources::Today());
            Warband::Get().CommitIntelHistory(std::move(history));
            logger::info("IntelWatch: recorded {} fact(s)", pending.size());
            pending.clear();
        }

        class TopicSink final : public RE::BSTEventSink<RE::TESTopicInfoEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_event, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
            {
                using Type = RE::TESTopicInfoEvent::TopicInfoEventType;
                if (!a_event || a_event->type.get() != Type::kTopicBegin) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (entryInfo != 0 && a_event->topicInfoFormID == entryInfo) {
                    SKSE::GetTaskInterface()->AddTask([]() { OnIntelTopicBegin(); });
                } else {
                    SKSE::GetTaskInterface()->AddTask([]() { PrepareThrottled(); });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        static TopicSink topicSink;
        intelInfos = ResolveIntelInfos();
        entryInfo = intelInfos.contains("intel.layer.1") ? intelInfos.at("intel.layer.1") : 0;
        if (entryInfo == 0) {
            logger::warn("IntelWatch: no intel INFO forms resolved, not installed");
            return;
        }
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESTopicInfoEvent>(&topicSink);
        }
        logger::info("IntelWatch: installed, {} intel INFO form(s), GLOB-selected subtitles", intelInfos.size());
    }
}

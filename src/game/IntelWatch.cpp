#include "game/IntelWatch.h"

#include <algorithm>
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
// writing the SW_IntelSelect / SW_IntelPersona globals that the generated ESP uses as INFO
// conditions; the actual subtitles live in the ESP's localized STRINGS. The DLL's localized
// templates are formatted for the log only; players hear category-level lines from the ESP.
// This avoids the engine's subtitle caches entirely (no hooks, no runtime patches).
namespace SW::Game::IntelWatch
{
    namespace
    {
        constexpr std::string_view kInfoPrefix = "INFO:SW_Intel";
        constexpr auto             kRepeatGuard = std::chrono::seconds(2);

        // Written once in Install(), read-only afterwards.
        std::unordered_map<std::string, RE::FormID> intelInfos;
        RE::FormID                                  entryInfo{ 0 };

        // Main thread only (all work is queued through SKSE's task interface).
        std::vector<Domain::IntelFact>        pending;
        int                                   pendingPersona{ 0 };
        RE::FormID                            pendingSpeaker{ 0 };
        std::string                           lastBriefing;
        std::chrono::steady_clock::time_point lastCommit{};
        RE::FormID                                lastSpeaker{ 0 };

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

        void WriteGlobal(const char* a_edid, int a_value)
        {
            auto* glob = RE::TESForm::LookupByEditorID<RE::TESGlobal>(a_edid);
            if (!glob) {
                logger::warn("IntelWatch: {} global missing", a_edid);
                return;
            }
            glob->value = static_cast<float>(a_value);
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

        Pool intelPool;   // loaded once in Install(), not on every dialogue event

        std::string Pick(const std::vector<std::string>& a_keys, std::uint32_t a_seed)
        {
            return a_keys.empty() ? std::string{} : a_keys[a_seed % a_keys.size()];
        }

        std::string T(std::string_view a_key)
        {
            const char* text = L10n::T(a_key);
            return text ? text : std::string(a_key);
        }

        // Post not Person: the persona follows whoever currently holds intel.head. The number is
        // written to SW_IntelPersona so the ESP can pick that follower's own layer-4 subtitle.
        int PersonaOf(const Model& a_model, RE::FormID a_speaker)
        {
            const auto holders = a_model.posts.HoldersOf("intel.head");
            if (holders.empty()) return 0;
            // Post not Person, but the person still has to be the speaker. Never fall back to
            // holders.front(): that would let a stale faction rank borrow somebody else's voice.
            auto* speakerRef = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_speaker);
            auto* base       = speakerRef ? speakerRef->GetBaseObject() : nullptr;
            if (!base) return 0;
            for (const auto* holder : holders) {
                const auto* member = a_model.roster.FindMember(holder->member);
                if (!member) continue;
                for (const auto& form : member->forms) {
                    LookupError error{};
                    auto*       npc = LookupForm(form, error);
                    if (npc && npc->GetFormID() == base->GetFormID()) {
                        return Domain::PersonaIndexOf(member->identityFaction);
                    }
                }
            }
            return 0;
        }

        std::string PersonaKey(int a_persona)
        {
            switch (a_persona) {
                case 1: return "intel.persona.serana";
                case 2: return "intel.persona.recorder";
                case 3: return "intel.persona.aniya";
                case 4: return "intel.persona.sofia";
                case 5: return "intel.persona.ashe";
                case 6: return "intel.persona.lydia";
                case 7: return "intel.persona.neisa";
                case 8: return "intel.persona.aphrodelyn";
                case 9: return "intel.persona.onean";
                case 10: return "intel.persona.auri";
                case 11: return "intel.persona.altair";
                case 12: return "intel.persona.yuki";
                default: return "intel.persona.generic";
            }
        }

        void Prepare()
        {
            pending.clear();
            pendingPersona = 0;
            const auto model = Warband::Get().GetModel();
            if (!model) return;
            const float today = IntelSources::Today();
            const auto& history = model->state.intelHistory;
            const auto  seed = static_cast<std::uint32_t>(history.briefings) * 31u +
                               static_cast<std::uint32_t>(std::max(0.0f, today * 7.0f));

            auto facts = IntelSources::Gather(*model);
            auto selected = Domain::Select(facts, history, today, 2, seed);
            pending = selected;
            const int category = selected.empty() ? 0 : static_cast<int>(Domain::TopicOf(selected.front()));
            pendingPersona = PersonaOf(*model, pendingSpeaker);

            const auto& pool = intelPool;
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
                         T(PersonaKey(pendingPersona)), T(Pick(pool.summary, seed)));
        }

        void Commit();   // defined below

        void OnIntelTopicBegin(RE::FormID a_speaker)
        {
            const auto now = std::chrono::steady_clock::now();
            // Same speaker + same entry INFO within two seconds is a duplicated event, not a new
            // briefing. Dedup BEFORE touching the GLOBs and before recording: a skipped event must
            // never leave the displayed category different from the remembered one (M-2).
            if (a_speaker == lastSpeaker && now - lastCommit < kRepeatGuard) return;
            lastSpeaker = a_speaker;
            lastCommit = now;
            pendingSpeaker = a_speaker;

            Prepare();
            // Write both selectors ONLY here, and only for a briefing we are about to record.
            // Layers 2 and 4 play later, so entry time is still before their conditions are read.
            const int category = pending.empty() ? 0 : static_cast<int>(Domain::TopicOf(pending.front()));
            WriteGlobal("SW_IntelSelect", category);
            WriteGlobal("SW_IntelPersona", pendingPersona);
            logger::info("IntelWatch: selection {}, persona {}", category, pendingPersona);
            Commit();
        }

        void Commit()
        {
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
                    const auto* speakerRef = a_event->speakerRef.get();
                    const auto  speaker    = speakerRef ? speakerRef->GetFormID() : RE::FormID{ 0 };
                    SKSE::GetTaskInterface()->AddTask([speaker]() { OnIntelTopicBegin(speaker); });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        static TopicSink topicSink;
        intelPool  = LoadPool();
        intelInfos = ResolveIntelInfos();
        entryInfo  = intelInfos.contains("intel.layer.1") ? intelInfos.at("intel.layer.1") : 0;
        if (entryInfo == 0) {
            logger::error("IntelWatch: no intel INFO forms resolved - check deployed esp_forms.json; intelligence officer disabled");
            return;
        }
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESTopicInfoEvent>(&topicSink);
        }
        logger::info("IntelWatch: installed, {} intel INFO form(s), GLOB-selected subtitles", intelInfos.size());
    }
}

#include "game/IntelWatch.h"

#include <array>
#include <chrono>
#include <format>
#include <mutex>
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

// docs/18 3.3: never dereference game objects on the event thread. Both sinks only look at form
// ids / menu names, then hand the work to the main thread through SKSE's task interface.
namespace SW::Game::IntelWatch
{
    namespace
    {
        constexpr std::string_view kInfoPrefix = "INFO:SW_Intel";
        constexpr auto             kRepeatGuard = std::chrono::seconds(2);
        constexpr std::array<const char*, 5> kLayerKeys{
            "intel.layer.1", "intel.layer.2", "intel.layer.3", "intel.layer.4", "intel.layer.5" };

        // Written once in Install(), read-only afterwards.
        std::unordered_map<std::string, RE::FormID> intelInfos;
        std::array<RE::FormID, 5>                   layerForms{};
        RE::FormID                                  entryInfo{ 0 };

        std::mutex                            linesLock;   // lastLines is read from the hooked ctor too
        std::array<std::string, 5>            lastLines;
        std::vector<Domain::IntelFact>        pending;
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

        // The generated ESP is localized (STRINGS), but the officer's line depends on live game state.
        // Overwriting NAM1 on the main thread before the topic is selected is the only way to keep
        // the two-part dialogue (S-36) while still using L10n for every string.
        void WriteResponse(const std::string& a_key, const std::string& a_text)
        {
            const auto it = intelInfos.find(a_key);
            if (it == intelInfos.end()) return;
            auto* info = RE::TESForm::LookupByID<RE::TESTopicInfo>(it->second);
            if (!info) return;
            RE::TESTopicInfo::TESResponseList list{};
            auto* responses = info->GetResponseList(&list);
            if (!responses) return;
            for (auto* r = responses->head; r; r = r->next) {
                r->responseText = RE::BSFixedString(a_text.c_str());
            }
            logger::info("IntelWatch: wrote {} -> '{}'", a_key, a_text);
        }

        // The engine constructs a DialogueItem immediately before a line is shown (CommonLibSSE-NG
        // RELOCATION_ID 34413 / 35220). Patching its responses at construction is the earliest
        // reachable point: kTopicBegin already fires after the subtitle text has been taken.
        using CtorFn = RE::DialogueItem* (*)(RE::DialogueItem*, RE::TESQuest*, RE::TESTopic*,
                                             RE::TESTopicInfo*, RE::TESObjectREFR*);
        std::uintptr_t originalCtor{ 0 };

        void PatchDialogueItem(RE::DialogueItem* a_item)
        {
            if (!a_item || !a_item->info) return;
            const auto fid = a_item->info->GetFormID();
            for (std::size_t i = 0; i < layerForms.size(); ++i) {
                if (layerForms[i] == 0 || layerForms[i] != fid) continue;
                const std::scoped_lock l(linesLock);
                for (auto* r : a_item->responses) {
                    if (r) r->text = lastLines[i].c_str();
                }
                logger::info("IntelWatch: hook patched DialogueItem 0x{:08X} -> '{}'", fid, lastLines[i]);
                return;
            }
        }

        RE::DialogueItem* DialogueItemCtorHook(RE::DialogueItem* a_self, RE::TESQuest* a_quest,
                                                RE::TESTopic* a_topic, RE::TESTopicInfo* a_info,
                                                RE::TESObjectREFR* a_speaker)
        {
            const auto fn = reinterpret_cast<CtorFn>(originalCtor);
            auto*      item = fn(a_self, a_quest, a_topic, a_info, a_speaker);
            if (item) PatchDialogueItem(item);
            return item;
        }

        void InstallSubtitleHook()
        {
            REL::Relocation<std::uintptr_t> ctor{ RELOCATION_ID(34413, 35220) };
            originalCtor = ctor.write_branch<5>(&DialogueItemCtorHook);
            logger::info("IntelWatch: DialogueItem ctor hook installed (orig 0x{:X})", originalCtor);
        }

        // The subtitle actually shown by the game is DialogueResponse::text inside
        // MenuTopicManager::dialogueList - a COPY made when the dialogue menu builds its topic list.
        // Overwriting TESTopicInfo's NAM1 alone only affects lists built afterwards, so both places
        // must be patched, on every INFO event (the linked topics rebuild the list as they play).
        void ApplyLines()
        {
            const std::scoped_lock l(linesLock);
            for (std::size_t i = 0; i < kLayerKeys.size(); ++i) {
                WriteResponse(kLayerKeys[i], lastLines[i]);
            }
            auto* mgr = RE::MenuTopicManager::GetSingleton();
            if (!mgr) return;
            int patched = 0;
            const auto patchList = [&](RE::BSSimpleList<RE::MenuTopicManager::Dialogue*>* a_list) {
                if (!a_list) return;
                for (auto* d : *a_list) {
                    if (!d || !d->parentTopicInfo) continue;
                    const auto fid = d->parentTopicInfo->GetFormID();
                    for (std::size_t i = 0; i < layerForms.size(); ++i) {
                        if (layerForms[i] == 0 || layerForms[i] != fid) continue;
                        for (auto* r : d->responses) {
                            if (r) {
                                r->text = lastLines[i].c_str();
                                ++patched;
                            }
                        }
                        break;
                    }
                }
            };
            patchList(mgr->dialogueList);
            // Linked topics keep their lists on a stack; patch them too so the next layer is ready
            // before its subtitle is taken.
            for (auto* n = mgr->dialogueListStack; n; n = n->next) patchList(n->item);
            logger::info("IntelWatch: applied to dialogueList ({} response(s) patched)", patched);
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

            const auto  pool = LoadPool();
            const float since = history.lastBriefing >= 0.0f ? today - history.lastBriefing : 0.0f;
            const auto  calendar = RE::Calendar::GetSingleton();
            const float hour = calendar ? calendar->GetHour() : 12.0f;
            const std::string time = T(hour < 6.0f || hour >= 20.0f ? "intel.time.night" : "intel.time.day");

            // (1) greeting - varies with the gap since the last briefing
            const std::string greeting = since >= 3.0f ? "intel.greet.long" : Pick(pool.greeting, seed);
            // (2) intelligence - real facts only; an empty pool falls back to a fixed line, never a made-up state
            std::string briefing;
            for (const auto& f : selected) {
                if (!briefing.empty()) briefing += "  ";
                briefing += L10n::Format(f.templateKey, f.args);
            }
            if (briefing.empty()) briefing = T(Pick(pool.empty, seed));
            // (3) situation, (4) persona, (5) summary
            const std::string context = L10n::Format(Pick(pool.context, seed), { { "time", time } });
            const std::string persona = T(PersonaKey(*model));
            const std::string summary = T(Pick(pool.summary, seed));

            {
                const std::scoped_lock l(linesLock);
                lastLines = { T(greeting), briefing, context, persona, summary };
            }
            ApplyLines();
            logger::info("IntelWatch: briefing prepared ({} fact(s), seed {}) [1] {} | [2] {} | [3] {} | [4] {} | [5] {}",
                         selected.size(), seed, lastLines[0], lastLines[1], lastLines[2], lastLines[3], lastLines[4]);
        }

        void Commit();   // defined below

        // MenuOpenCloseEvent is NOT dispatched in this build (confirmed 2026-12-05: neither the
        // 0.3.1 S-33 menu probe nor IntelWatch ever saw one). TESTopicInfoEvent is reliable.
        // Any INFO starting arms the first briefing; throttled so the linked chain does not recompute.
        void PrepareThrottled()
        {
            const auto now = std::chrono::steady_clock::now();
            if (now - lastPrepare < std::chrono::seconds(3)) {
                ApplyLines();   // the list was rebuilt for a linked topic: re-apply the current lines
                return;
            }
            lastPrepare = now;
            Prepare();
        }

        // Called on every click of "Any news?". Layers 2..5 play 1-5 s after the entry INFO, so
        // rewriting their NAM1 here is in time. Prepare() sets pending, Commit() records exactly
        // those facts -> the seed advances and anti-repeat/cooldown actually take effect.
        void OnIntelTopicBegin()
        {
            Prepare();
            // Reliable channel: the 0.3.1 Notify() path. The dialogue subtitle pipeline keeps its
            // own copies of the response text, so the real intelligence is also shown as a HUD
            // line the moment the topic is selected. Not a popup, does not pause the game.
            if (!lastLines[1].empty()) {
                RE::SendHUDMessage::ShowHUDMessage(lastLines[1].c_str(), nullptr, false);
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
                if (!a_event) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (a_event->type.get() == Type::kTopicEnd) {
                    // The next line's text is taken between kTopicEnd and kTopicBegin.
                    SKSE::GetTaskInterface()->AddTask([]() { ApplyLines(); });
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
        for (std::size_t i = 0; i < kLayerKeys.size(); ++i) {
            const auto it = intelInfos.find(kLayerKeys[i]);
            layerForms[i] = it == intelInfos.end() ? 0 : it->second;
        }
        if (entryInfo == 0) {
            logger::warn("IntelWatch: no intel INFO forms resolved, not installed");
            return;
        }
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESTopicInfoEvent>(&topicSink);
        }
        InstallSubtitleHook();
        logger::info("IntelWatch: installed, {} intel INFO form(s)", intelInfos.size());
    }
}

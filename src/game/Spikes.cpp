#include "game/Spikes.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <mutex>
#include <numeric>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/Json.h"
#include "core/Paths.h"
#include "domain/FormRef.h"
#include "game/FormLookup.h"
#include "game/GameForms.h"
#include "domain/ClassInference.h"
#include "game/ClassRulesStore.h"
#include "game/MemberSheetReader.h"
#include "game/Text.h"
#include "game/Warband.h"

namespace SW::Spikes
{
    namespace
    {
        std::mutex              lock;
        std::vector<std::string> dialogueProbeLines;
        bool                     probesInstalled = false;

        [[nodiscard]] std::int64_t NowMs()
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count();
        }

        void ProbeLog(std::string a_line)
        {
            logger::info("[dev] {}", a_line);
            const std::scoped_lock l(lock);
            dialogueProbeLines.push_back(std::move(a_line));
            // 0.3.2: a DUMP can emit ~50 lines on its own, so keep a wider window than the 0.3.1 cap.
            if (dialogueProbeLines.size() > 200) {
                dialogueProbeLines.erase(dialogueProbeLines.begin(), dialogueProbeLines.begin() + 50);
            }
        }

        const char* ProbeFormName(std::uint32_t a_id)
        {
            if (auto* form = RE::TESForm::LookupByID(a_id)) {
                if (const auto* name = form->GetName()) return name;
            }
            return "?";
        }

        // -------------------------------------------------------------- S-36 (0.3.2) ------------
        // The generated ESP is an ESL: the runtime FormID is the local ID plus the plugin's runtime
        // base. Resolve the temporary probe INFOs from esp_forms.json by EditorID prefix, exactly the
        // way DialogueWatch resolves SW_JoinTopic, instead of hardcoding a 0xFE0xx prefix.
        constexpr std::string_view kProbeInfoPrefix = "INFO:SW_IntelProbe";

        std::unordered_set<RE::FormID> probeInfos;   // filled once in Install, read-only afterwards
        std::atomic<bool>              s36Armed{ false };
        std::atomic<std::int64_t>      s36StartMs{ 0 };
        std::atomic<int>               s36Count{ 0 };
        // Pure INFO playback window (first->last kTopicBegin). elapsed from MARK start->end includes
        // walking to the NPC and clicking, so it must NOT be used for the 30 s judgement.
        std::atomic<std::int64_t>      s36FirstMs{ 0 };
        std::atomic<std::int64_t>      s36LastMs{ 0 };

        std::unordered_set<RE::FormID> ResolveProbeInfos()
        {
            std::unordered_set<RE::FormID> out;
            const auto                     forms = Json::Read(Paths::DataDir() / "esp_forms.json");
            if (!forms || !forms->contains("forms")) {
                logger::warn("S-36: esp_forms.json missing - S-36 INFO counting disabled");
                return out;
            }
            const auto plugin = forms->value("plugin", std::string{ "SkyrimWarband.esp" });
            for (const auto& [edid, idText] : (*forms)["forms"].items()) {
                if (!edid.starts_with(kProbeInfoPrefix) || !idText.is_string()) {
                    continue;
                }
                const auto ref = Domain::FormRef::Parse(plugin + "|" + idText.get<std::string>());
                Game::LookupError error{};
                if (auto* info = ref ? Game::Lookup<RE::TESTopicInfo>(*ref, error) : nullptr) {
                    out.insert(info->GetFormID());
                } else {
                    logger::warn("S-36: {} lookup failed ({})", edid, Game::ToString(error));
                }
            }
            return out;
        }

        // -------------------------------------------------------------- S-31 / S-32 (0.3.1) ----
        // S-31: does TESTopicInfoEvent fire for a topic with no script fragment, and can we match the
        //       selected topic? S-32: what does a gold transfer during a hire dialogue look like?
        class TopicInfoProbeSink final : public RE::BSTEventSink<RE::TESTopicInfoEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_event, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
            {
                if (!a_event) return RE::BSEventNotifyControl::kContinue;
                const char* speaker = "-";
                if (auto* ref = a_event->speakerRef.get()) {
                    if (const auto* name = ref->GetDisplayFullName()) speaker = name;
                }
                auto*       mgr = RE::MenuTopicManager::GetSingleton();
                std::string selected = "-";
                if (mgr && mgr->lastSelectedDialogue) {
                    const auto* info = mgr->lastSelectedDialogue->parentTopicInfo;
                    selected = std::format("'{}'/0x{:08X}", mgr->lastSelectedDialogue->topicText.c_str(),
                        info ? info->GetFormID() : 0);
                }
                ProbeLog(std::format("S-31: type={} stage={} info=0x{:08X} speaker='{}' menuOpen={} selected={}",
                    a_event->type.underlying(), a_event->stage, a_event->topicInfoFormID, speaker,
                    mgr && mgr->menuOpen, selected));

                // S-36: count every temporary probe INFO that actually plays inside the armed window.
                // The window is opened/closed by the MARK S-36 start / end buttons on the dev page.
                using Type = RE::TESTopicInfoEvent::TopicInfoEventType;
                if (s36Armed.load(std::memory_order_relaxed) &&
                    a_event->type.get() == Type::kTopicBegin &&
                    probeInfos.contains(a_event->topicInfoFormID)) {
                    const auto n = s36Count.fetch_add(1, std::memory_order_relaxed) + 1;
                    const auto t = NowMs() - s36StartMs.load(std::memory_order_relaxed);
                    if (n == 1) s36FirstMs.store(t, std::memory_order_relaxed);
                    s36LastMs.store(t, std::memory_order_relaxed);
                    ProbeLog(std::format("S-36: info=0x{:08X} n={} t={}ms", a_event->topicInfoFormID, n, t));
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class MenuProbeSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (!a_event) return RE::BSEventNotifyControl::kContinue;
                const std::string_view name{ a_event->menuName.c_str() };
                if (name != "DialogueMenu" && name != "BarterMenu" && name != "ContainerMenu" && name != "InventoryMenu") {
                    return RE::BSEventNotifyControl::kContinue;
                }
                ProbeLog(std::format("S-33: menu {} {}", name, a_event->opening ? "OPEN" : "CLOSE"));
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class ContainerProbeSink final : public RE::BSTEventSink<RE::TESContainerChangedEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
            {
                if (!a_event || a_event->baseObj != Game::kGoldBase) return RE::BSEventNotifyControl::kContinue;
                auto*         mgr = RE::MenuTopicManager::GetSingleton();
                const bool    menuOpen = mgr && mgr->menuOpen;
                std::uint32_t lastInfo = mgr && mgr->lastTopicInfo ? mgr->lastTopicInfo->GetFormID() : 0;
                auto*         ui = RE::UI::GetSingleton();
                const bool    barterOpen = ui && ui->IsMenuOpen("BarterMenu");
                const bool    containerOpen = ui && ui->IsMenuOpen("ContainerMenu");
                ProbeLog(std::format("S-32: gold x{} old=0x{:08X} ({}) new=0x{:08X} ({}) menuOpen={} barterOpen={} containerOpen={} lastInfo=0x{:08X}",
                    a_event->itemCount, a_event->oldContainer, ProbeFormName(a_event->oldContainer),
                    a_event->newContainer, ProbeFormName(a_event->newContainer), menuOpen, barterOpen, containerOpen, lastInfo));
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // -------------------------------------------------------------- S-35 (0.3.2) ------------
        // There is no CanFastTravelToMarker()/IsMapMarkerVisible() in CommonLibSSE-NG. What actually
        // exists is ExtraMapMarker -> MapMarkerData::Flag plus LocationDiscovery::Event. This sink
        // answers the S-35 question "is there a reliable runtime path for 'player has not been here'?".
        class LocationDiscoveryProbeSink final : public RE::BSTEventSink<RE::LocationDiscovery::Event>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::LocationDiscovery::Event* a_event,
                RE::BSTEventSource<RE::LocationDiscovery::Event>*) override
            {
                if (!a_event) return RE::BSEventNotifyControl::kContinue;
                const char* name = "-";
                if (a_event->mapMarkerData) {
                    if (const char* n = a_event->mapMarkerData->locationName.GetFullName(); n && *n) name = n;
                }
                const char* world = a_event->worldspaceID ? a_event->worldspaceID : "-";
                ProbeLog(std::format("S-35: discovered name='{}' world={}", name, world));
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // S-34: the EDID list is only a probe checklist, NOT a truth table. Missing IDs are expected
        // (and are the reason we also enumerate the real TESQuest form array as a control).
        std::vector<std::string> QuestProbeEDIDs()
        {
            std::vector<std::string> ids;
            for (int i = 101; i <= 106; ++i) ids.push_back(std::format("MQ{}", i));
            for (int i = 0; i <= 6; ++i) ids.push_back(std::format("C{:02d}", i));
            for (int i = 1; i <= 7; ++i) ids.push_back(std::format("MG{:02d}", i));
            for (int i = 0; i <= 9; ++i) ids.push_back(std::format("TG{:02d}", i));
            for (int i = 1; i <= 10; ++i) ids.push_back(std::format("DB{:02d}", i));
            return ids;
        }

        struct MarkerRow
        {
            std::uint32_t form;
            std::string   name;
            bool          visible;
            bool          canTravel;
            bool          showAllHidden;
            float         x;
            float         y;
            float         z;
            double        dist2;
        };
    }

    void InstallDialogueProbes()
    {
        if (probesInstalled) return;
        static TopicInfoProbeSink         topicSink;
        static ContainerProbeSink         containerSink;
        static MenuProbeSink              menuSink;
        static LocationDiscoveryProbeSink discoverySink;
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESTopicInfoEvent>(&topicSink);
            holder->AddEventSink<RE::TESContainerChangedEvent>(&containerSink);
            if (auto* ui = RE::UI::GetSingleton()) {
                ui->AddEventSink<RE::MenuOpenCloseEvent>(&menuSink);
            }
            probeInfos = ResolveProbeInfos();

            if (auto* source = RE::LocationDiscovery::GetEventSource()) {
                source->AddEventSink(&discoverySink);
                logger::info("S-35: LocationDiscovery sink installed");
            } else {
                logger::warn("S-35: no LocationDiscovery event source");
            }
            probesInstalled = true;
            logger::info("S-31/S-32/S-34/S-35/S-36: probes installed ({} S-36 INFO forms)", probeInfos.size());
        } else {
            logger::error("S-31/S-32/S-34/S-35/S-36: no script event source holder");
        }
    }

    std::string DialogueProbeText()
    {
        const std::scoped_lock l(lock);
        if (dialogueProbeLines.empty()) {
            return "No events yet. Use DUMP quests / DUMP markers, or select the existing report topic (S-31) and hire a paid follower (S-32).";
        }
        std::string out;
        for (const auto& line : dialogueProbeLines) out += line + "\n";
        return out;
    }

    void ClearDialogueProbes()
    {
        const std::scoped_lock l(lock);
        dialogueProbeLines.clear();
    }

    void MarkDialogueProbe(std::string a_note)
    {
        // S-36: the two MARK buttons open/close the measurement window; the INFO count is filtered
        // by the resolved FormIDs in TopicInfoProbeSink, so unrelated dialogue cannot inflate it.
        if (a_note == "S-36 start") {
            s36FirstMs.store(0, std::memory_order_relaxed);
            s36LastMs.store(0, std::memory_order_relaxed);
            s36Count.store(0, std::memory_order_relaxed);
            s36StartMs.store(NowMs(), std::memory_order_relaxed);
            s36Armed.store(true, std::memory_order_relaxed);
            ProbeLog("S-36: start");
            return;
        }
        if (a_note == "S-36 end") {
            // Ignore repeated clicks (the first end already closed the window).
            if (!s36Armed.exchange(false, std::memory_order_relaxed)) {
                return;
            }
            const auto elapsed = NowMs() - s36StartMs.load(std::memory_order_relaxed);
            const auto count = s36Count.exchange(0, std::memory_order_relaxed);
            const auto playback = s36LastMs.load(std::memory_order_relaxed) - s36FirstMs.load(std::memory_order_relaxed);
            ProbeLog(std::format("S-36: end infos={} playback={}ms elapsed={}ms", count, playback, elapsed));
            return;
        }
        ProbeLog(std::format("S-33: MARK {}", a_note));
    }

    void DumpQuests()
    {
        const auto  ids = QuestProbeEDIDs();
        std::size_t found = 0;
        std::string notFound;
        for (const auto& edid : ids) {
            auto* quest = RE::TESForm::LookupByEditorID<RE::TESQuest>(edid);
            if (!quest) {
                if (!notFound.empty()) notFound += ",";
                notFound += edid;
                continue;
            }
            ++found;
            ProbeLog(std::format(
                "S-34: quest={} form=0x{:08X} stage={} current={} active={} running={} completed={} enabled={}",
                edid, quest->GetFormID(), quest->GetCurrentStageID(), quest->currentStage,
                quest->IsActive() ? 1 : 0, quest->IsRunning() ? 1 : 0,
                quest->IsCompleted() ? 1 : 0, quest->IsEnabled() ? 1 : 0));
        }
        if (!notFound.empty()) {
            ProbeLog(std::format("S-34: NOTFOUND ({}) {}", ids.size() - found, notFound));
        }

        // Control group: how many quests are actually loaded and how many have a non-empty EditorID.
        // If this is zero, "MQ101 not found" means the EDID table is empty, not that stages are unreadable.
        std::size_t quests = 0;
        std::size_t named = 0;
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            for (auto* quest : data->GetFormArray<RE::TESQuest>()) {
                if (!quest) continue;
                ++quests;
                const char* edid = quest->GetFormEditorID();
                if (edid && *edid) {
                    ++named;
                    if (named <= 12) {
                        ProbeLog(std::format("S-34: enum form=0x{:08X} edid={} stage={}",
                            quest->GetFormID(), edid, quest->GetCurrentStageID()));
                    }
                }
            }
        }
        ProbeLog(std::format("S-34: summary queried={} found={} quests={} named={} edidTable={}",
            ids.size(), found, quests, named, named > 0 ? "ok" : "empty"));
    }

    void DumpMarkers()
    {
        auto*       player = RE::PlayerCharacter::GetSingleton();
        const auto  playerPos = player ? player->GetPosition() : RE::NiPoint3{ 0.0f, 0.0f, 0.0f };

        std::vector<MarkerRow> rows;
        std::size_t            formArrayRefs = 0;
        std::size_t            runtimeRefs = 0;
        std::size_t            markers = 0;
        std::size_t            visible = 0;
        std::size_t            canTravel = 0;

        // Control group (S-35 in-game finding, 2026-12-05): GetFormArray<TESObjectREFR>() is EMPTY
        // in this build (refs=0), because runtime references live in loaded cells, not the data
        // handler's form arrays. Keep the count so the finding stays visible in the log.
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            for (auto* refr : data->GetFormArray<RE::TESObjectREFR>()) {
                if (refr) ++formArrayRefs;
            }
        }

        auto collect = [&](RE::TESObjectREFR* refr) {
            auto* extra = refr->extraList.GetByType<RE::ExtraMapMarker>();
            if (!extra || !extra->mapData) return;
            ++markers;
            auto*       map = extra->mapData;
            const bool  isVisible = map->flags.any(RE::MapMarkerData::Flag::kVisible);
            const bool  isTravel = map->flags.any(RE::MapMarkerData::Flag::kCanTravelTo);
            const bool  isHidden = map->flags.any(RE::MapMarkerData::Flag::kShowAllHidden);
            if (isVisible) ++visible;
            if (isTravel) ++canTravel;
            const auto  pos = refr->GetPosition();
            const double dx = pos.x - playerPos.x;
            const double dy = pos.y - playerPos.y;
            const double dz = pos.z - playerPos.z;
            const char* n = map->locationName.GetFullName();
            std::string name = (n && *n) ? n : "-";
            if (name == "-") {
                if (const char* d = refr->GetDisplayFullName(); d && *d) name = d;
            }
            rows.push_back({ refr->GetFormID(), std::move(name), isVisible, isTravel, isHidden,
                             pos.x, pos.y, pos.z, dx * dx + dy * dy + dz * dz });
        };

        // Real path: iterate references in currently attached cells. This is local to the player's
        // loaded grid, which is exactly what a "nearest undiscovered place" Provider needs.
        if (auto* tes = RE::TES::GetSingleton()) {
            tes->ForEachReference([&](RE::TESObjectREFR* refr) {
                if (refr) {
                    ++runtimeRefs;
                    collect(refr);
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
        } else {
            ProbeLog("S-35: no TES singleton");
        }

        // Complement: MapMenu carries the game's own GLOBAL discovered-marker list while the world
        // map is open. This is the cleanest source for an "already discovered" set.
        if (auto* ui = RE::UI::GetSingleton()) {
            if (auto menu = ui->GetMenu<RE::MapMenu>()) {
                if (auto* rd = menu->GetRuntimeData2()) {
                    const auto count = static_cast<std::uint32_t>(rd->mapMarkers.size());
                    ProbeLog(std::format("S-35: menu markers={}", count));
                    for (std::uint32_t i = 0; i < count && i < 10; ++i) {
                        const auto& m = rd->mapMarkers[i];
                        const char* n = m.fullName ? m.fullName->GetFullName() : nullptr;
                        ProbeLog(std::format("S-35: menu[{}] name='{}' type={} door={} form=0x{:08X}",
                            i, (n && *n) ? n : "-", m.type, m.door, m.form ? m.form->GetFormID() : 0));
                    }
                }
            } else {
                ProbeLog("S-35: menu=closed (open the world map, then DUMP markers again)");
            }
        }

        // First 40 in form-array order + the 10 nearest to the player; de-duplicate before printing.
        std::vector<std::size_t> nearest(rows.size());
        std::iota(nearest.begin(), nearest.end(), 0);
        std::sort(nearest.begin(), nearest.end(),
            [&](std::size_t a, std::size_t b) { return rows[a].dist2 < rows[b].dist2; });
        std::vector<std::size_t> chosen;
        for (std::size_t i = 0; i < rows.size() && i < 40; ++i) chosen.push_back(i);
        for (std::size_t k = 0; k < nearest.size() && k < 10; ++k) {
            if (std::find(chosen.begin(), chosen.end(), nearest[k]) == chosen.end()) {
                chosen.push_back(nearest[k]);
            }
        }
        for (auto i : chosen) {
            const auto& r = rows[i];
            ProbeLog(std::format(
                "S-35: refr=0x{:08X} name='{}' visible={} canTravel={} showAllHidden={} pos=({:.0f},{:.0f},{:.0f}) dist={:.0f}",
                r.form, r.name, r.visible ? 1 : 0, r.canTravel ? 1 : 0, r.showAllHidden ? 1 : 0,
                r.x, r.y, r.z, std::sqrt(r.dist2)));
        }
        ProbeLog(std::format("S-35: summary formArrayRefs={} runtimeRefs={} markers={} visible={} canTravel={} printed={}",
            formArrayRefs, runtimeRefs, markers, visible, canTravel, chosen.size()));
    }

    void DumpSheet(std::string a_member)
    {
        if (a_member.empty()) {
            ProbeLog("S-37: select a member in the roster first, then press DUMP sheet");
            return;
        }
        // RE:: objects are read on the main thread only; the page button runs on the render thread.
        SKSE::GetTaskInterface()->AddTask([id = std::move(a_member)]() {
            float today = 0.0f;
            if (auto* calendar = RE::Calendar::GetSingleton()) today = calendar->GetDaysPassed();
            ProbeLog(std::format("S-37: ---- DUMP sheet member={} day={:.2f} ----", id, today));
            const auto target = Game::Warband::Get().SheetTarget(id);
            for (auto& line : Game::MemberSheetReader::Diagnose(id, target, today)) {
                ProbeLog(std::move(line));
            }
        });
    }

    void DumpClasses()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            const auto model = Game::Warband::Get().GetModel();
            if (!model) {
                ProbeLog("S-44: no model yet");
                return;
            }
            float today = 0.0f;
            if (auto* calendar = RE::Calendar::GetSingleton()) today = calendar->GetDaysPassed();
            const auto& rules = Game::ClassRulesStore::Get();
            ProbeLog(std::format("S-44: ---- DUMP classes day={:.2f} rules: {} systems, {} lines ----", today, rules.systems.size(), rules.lines.size()));
            int count = 0;
            for (const auto& member : model->roster.members) {
                if (member.isPlayer || member.status != Domain::MemberStatus::Active) continue;
                const auto sheet = Game::MemberSheetReader::Collect(member.id, Game::Warband::Get().SheetTarget(member.id), today);
                const auto cls = Domain::Infer(sheet, rules);
                std::string path;
                for (const auto& id : cls.path) path += (path.empty() ? "" : "/") + id;
                std::string top;
                for (const auto& e : cls.evidence) top += std::format("{}{}={:.2f}(sk {:.0f},pk {})", top.empty() ? "" : " ", e.line, e.score, e.skill, e.perks);
                std::string branches;
                for (const auto& [id, n] : cls.branches) branches += std::format("{}{}={}", branches.empty() ? "" : ",", id, n);
                ProbeLog(std::format("S-44: {} lv={} src={} -> {} [{}] conf={:.2f}{} top=[{}] branches=[{}]", Game::Text::MemberName(*model, member.id),
                    sheet.level, static_cast<int>(sheet.source), path, cls.reason, cls.confidence, cls.lowLevel ? " lowLevel" : "", top, branches));
                ++count;
            }
            ProbeLog(std::format("S-44: ---- {} member(s) ----", count));
        });
    }
}

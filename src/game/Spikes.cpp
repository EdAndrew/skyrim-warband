#include "game/Spikes.h"

#include "domain/FormRef.h"
#include "game/BaseFormFactions.h"
#include "game/FormLookup.h"
#include "game/StationSync.h"

namespace SW::Spikes
{
    namespace
    {
        std::mutex lock;

        // ---------------------------------------------------------------- S-12
        std::string rankProbe;

        // ---------------------------------------------------------------- S-16
        std::optional<CrosshairTarget> lastCrosshair;
        std::chrono::steady_clock::time_point lastCrosshairTime;
        std::optional<CrosshairTarget> lastPick;

        CrosshairTarget Describe(RE::TESObjectREFR* a_ref)
        {
            CrosshairTarget t;
            t.name = a_ref->GetDisplayFullName() ? a_ref->GetDisplayFullName() : "";
            if (auto* base = a_ref->GetBaseObject()) {
                if (auto* file = base->GetFile(0)) {
                    t.form = std::format("{}|0x{:06X}", file->GetFilename(), base->GetLocalFormID());
                }
            }
            if (auto* actor = a_ref->As<RE::Actor>()) {
                t.isActor = true;
                // PotentialFollowerFaction (Skyrim.esm 0x05C84D); BGSDefaultObjectManager::GetObject collides with the Windows GetObject macro
                auto* potential = RE::TESForm::LookupByID<RE::TESFaction>(0x0005C84D);
                t.isFollowerCandidate = potential && actor->IsInFaction(potential);
            }
            return t;
        }

        class CrosshairSink final : public RE::BSTEventSink<SKSE::CrosshairRefEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const SKSE::CrosshairRefEvent* a_event, RE::BSTEventSource<SKSE::CrosshairRefEvent>*) override
            {
                if (a_event && a_event->crosshairRef) {
                    auto target = Describe(a_event->crosshairRef.get());
                    const std::scoped_lock l(lock);
                    lastCrosshair = std::move(target);
                    lastCrosshairTime = std::chrono::steady_clock::now();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void SetBaseRank(std::string a_npcRef, std::string a_factionEdid, int a_rank)
    {
        SKSE::GetTaskInterface()->AddTask([npcRef = std::move(a_npcRef), edid = std::move(a_factionEdid), a_rank]() {
            std::string text;
            auto*       faction = RE::TESForm::LookupByEditorID<RE::TESFaction>(edid);
            const auto  ref = Domain::FormRef::Parse(npcRef);
            Game::LookupError error{};
            auto*       npc = ref ? Game::Lookup<RE::TESNPC>(*ref, error) : nullptr;
            if (!faction) {
                // EditorIDs of ESL records are not always kept at runtime; fall back to the forms map entry
                if (auto* data = RE::TESDataHandler::GetSingleton()) {
                    static const std::unordered_map<std::string, std::uint32_t> ids{ { "SW_Warband", 0x800 }, { "SW_Rank", 0x801 }, { "SW_PostGrade", 0x802 } };
                    if (const auto it = ids.find(edid); it != ids.end()) {
                        faction = data->LookupForm<RE::TESFaction>(it->second, "SkyrimWarband.esp");
                    }
                }
            }
            if (!faction || !npc) {
                text = std::format("faction {} or npc {} not found", edid, npcRef);
            } else {
                const auto before = Game::BaseFormFactions::RankIn(npc, faction);
                Game::BaseFormFactions::Inject(npc, faction, static_cast<std::int8_t>(a_rank));
                RE::Actor* actor = nullptr;
                if (auto* lists = RE::ProcessLists::GetSingleton()) {
                    lists->ForEachHighActor([&](RE::Actor* a) {
                        if (a && a->GetActorBase() == npc) {
                            actor = a;
                            return RE::BSContainer::ForEachResult::kStop;
                        }
                        return RE::BSContainer::ForEachResult::kContinue;
                    });
                }
                const int actorRank = actor && actor->IsInFaction(faction) ? actor->GetFactionRank(faction, false) : -99;
                text = std::format("{} / {}: base rank {} -> {}; loaded actor {} reports rank {}",
                    npc->GetName(), edid, before ? std::to_string(*before) : "none"s, a_rank,
                    actor ? "found" : "NOT LOADED", actorRank == -99 ? "n/a"s : std::to_string(actorRank));
            }
            logger::info("S-12: {}", text);
            const std::scoped_lock l(lock);
            rankProbe = text;
        });
    }

    std::string LastRankProbe()
    {
        const std::scoped_lock l(lock);
        return rankProbe;
    }

    void InstallCrosshairWatcher()
    {
        static CrosshairSink sink;
        if (auto* source = SKSE::GetCrosshairRefEventSource()) {
            source->AddEventSink(&sink);
            logger::info("S-16: crosshair watcher installed");
        }
    }

    std::optional<CrosshairTarget> LastCrosshairTarget()
    {
        const std::scoped_lock l(lock);
        if (!lastCrosshair) {
            return std::nullopt;
        }
        auto t = *lastCrosshair;
        t.secondsAgo = std::chrono::duration<float>(std::chrono::steady_clock::now() - lastCrosshairTime).count();
        return t;
    }

    void QueryPickTarget()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            std::optional<CrosshairTarget> result;
            if (auto* pick = RE::CrosshairPickData::GetSingleton()) {
                if (auto ref = pick->GetActiveTarget().get()) {
                    result = Describe(ref.get());
                }
            }
            logger::info("S-16: CrosshairPickData target = {}", result ? result->name : "none"s);
            const std::scoped_lock l(lock);
            lastPick = std::move(result);
        });
    }

    std::optional<CrosshairTarget> LastPickQuery()
    {
        const std::scoped_lock l(lock);
        return lastPick;
    }

    std::optional<CrosshairTarget> CurrentPickTarget() { return LastPickQuery(); }

    namespace
    {
        std::string s13Status = "S-13: no action yet";
        constexpr std::string_view kS13Plugin = "SW_SpikeS13.esp";

        RE::TESGlobal* S13Global(int a_index)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            return data ? data->LookupForm<RE::TESGlobal>(a_index == 0 ? 0x800 : 0x801, kS13Plugin) : nullptr;
        }
    }

    void GiveS13Book()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* book = data ? data->LookupForm<RE::TESObjectBOOK>(0x802, kS13Plugin) : nullptr;
            auto* player = RE::PlayerCharacter::GetSingleton();
            std::string text;
            if (!book || !player) {
                text = "S-13: book not found (is SW_SpikeS13.esp enabled?)";
            } else {
                player->AddObjectToContainer(book, nullptr, 1, nullptr);
                text = std::format("S-13: added book '{}' to the inventory", book->GetName());
            }
            logger::info("{}", text);
            const std::scoped_lock l(lock);
            s13Status = text;
        });
    }

    void SetS13Global(int a_index, float a_value)
    {
        SKSE::GetTaskInterface()->AddTask([a_index, a_value]() {
            std::string text;
            if (auto* g = S13Global(a_index)) {
                g->value = a_value;
                text = std::format("S-13: {} = {}", a_index == 0 ? "SWS_HelloChance" : "SWS_Flag", a_value);
            } else {
                text = "S-13: global not found (is SW_SpikeS13.esp enabled?)";
            }
            logger::info("{}", text);
            const std::scoped_lock l(lock);
            s13Status = text;
        });
    }

    std::string S13Status()
    {
        std::string values;
        if (auto* a = S13Global(0)) {
            values = std::format("  [SWS_HelloChance = {:g}, SWS_Flag = {:g}]", a->value, S13Global(1) ? S13Global(1)->value : -1.0f);
        }
        const std::scoped_lock l(lock);
        return s13Status + values;
    }

    // ---------------------------------------------------------------- S-21 / S-22 stations
    namespace
    {
        std::uint32_t                         stationMarker = 0;
        std::vector<RE::Actor*>               postedActors;
        std::string                           stationText = "none";
        std::string                           stationStatus;

        void ApplyPostings()
        {
            std::vector<Game::StationSync::Posting> postings;
            for (auto* a : postedActors) {
                postings.push_back({ a->GetName(), a, stationMarker });
            }
            const auto r = Game::StationSync::Apply(postings);
            const std::scoped_lock l(lock);
            stationStatus = std::format("applied: {} posted, {} parked, {} skipped", r.filled, r.parked, r.skipped.size());
        }
    }

    void StationHere()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            if (stationMarker && Game::StationSync::MoveMarkerToPlayer(stationMarker)) {
            } else if (const auto info = Game::StationSync::CreateMarkerAtPlayer()) {
                stationMarker = info->formId;
            }
            if (const auto info = Game::StationSync::Describe(stationMarker)) {
                const std::scoped_lock l(lock);
                stationText = std::format("{:08X} {} / {} ({:.0f}, {:.0f}, {:.0f})", info->formId, info->location, info->cell, info->x, info->y, info->z);
            }
            if (!postedActors.empty()) {
                ApplyPostings();
            }
        });
    }

    void StationPostTarget()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            RE::Actor* actor = nullptr;
            if (auto* pick = RE::CrosshairPickData::GetSingleton()) {
                if (auto ref = pick->GetActiveTarget().get()) {
                    actor = ref->As<RE::Actor>();
                }
            }
            if (!actor) {
                const std::scoped_lock l(lock);
                stationStatus = "no actor under the crosshair";
                return;
            }
            if (!stationMarker) {
                const std::scoped_lock l(lock);
                stationStatus = "set a station first";
                return;
            }
            if (std::ranges::find(postedActors, actor) == postedActors.end()) {
                postedActors.push_back(actor);
            }
            ApplyPostings();
        });
    }

    void StationUnpostAll()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            postedActors.clear();
            ApplyPostings();
        });
    }

    void StationGoTo()
    {
        SKSE::GetTaskInterface()->AddTask([]() { Game::StationSync::MovePlayerTo(stationMarker); });
    }

    void StationRefreshStatus()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            // after a reload the spike's memory is empty: adopt what slot 0 holds (proves that alias fills persist)
            const auto slot0 = Game::StationSync::Slot(0);
            if (!stationMarker && slot0.marker) {
                stationMarker = slot0.marker->GetFormID();
                if (const auto info = Game::StationSync::Describe(stationMarker)) {
                    const std::scoped_lock l(lock);
                    stationText = std::format("{:08X} {} / {} (restored from slot 0)", info->formId, info->location, info->cell);
                }
            }
            if (postedActors.empty() && slot0.actor) {
                postedActors.push_back(slot0.actor);
            }
            std::string text = std::format("slot 0: actor {}, marker {}\n", slot0.actor ? slot0.actor->GetName() : "-",
                slot0.marker ? std::format("{:08X}", slot0.marker->GetFormID()) : "-"s);
            for (auto* a : postedActors) {
                text += Game::StationSync::Status(a) + "\n";
            }
            const std::scoped_lock l(lock);
            stationStatus = text.empty() ? "nobody posted" : text;
        });
    }

    std::string StationText()
    {
        const std::scoped_lock l(lock);
        return stationText;
    }

    std::string StationStatus()
    {
        const std::scoped_lock l(lock);
        return stationStatus;
    }

    // ---------------------------------------------------------------- S-31 / S-32 v0.31 probes
    // S-31: does TESTopicInfoEvent fire for a topic with no script fragment, and can we match the
    //       selected topic? S-32: what does a gold transfer during a hire dialogue look like?
    namespace
    {
        constexpr std::uint32_t                kGoldBaseId = 0x0000000F;   // Gold001 (Skyrim.esm)
        std::vector<std::string>               dialogueProbeLines;
        bool                                   probesInstalled = false;

        void ProbeLog(std::string a_line)
        {
            logger::info("{}", a_line);
            const std::scoped_lock l(lock);
            dialogueProbeLines.push_back(std::move(a_line));
            if (dialogueProbeLines.size() > 60) {
                dialogueProbeLines.erase(dialogueProbeLines.begin(), dialogueProbeLines.begin() + 20);
            }
        }

        const char* ProbeFormName(std::uint32_t a_id)
        {
            if (auto* form = RE::TESForm::LookupByID(a_id)) {
                if (const auto* name = form->GetName()) return name;
            }
            return "?";
        }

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
                if (!a_event || a_event->baseObj != kGoldBaseId) return RE::BSEventNotifyControl::kContinue;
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
    }

    void InstallDialogueProbes()
    {
        if (probesInstalled) return;
        static TopicInfoProbeSink topicSink;
        static ContainerProbeSink containerSink;
        static MenuProbeSink       menuSink;
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESTopicInfoEvent>(&topicSink);
            holder->AddEventSink<RE::TESContainerChangedEvent>(&containerSink);
            if (auto* ui = RE::UI::GetSingleton()) {
                ui->AddEventSink<RE::MenuOpenCloseEvent>(&menuSink);
            }
            probesInstalled = true;
            logger::info("S-31/S-32: topic and gold probes installed");
        } else {
            logger::error("S-31/S-32: no script event source holder");
        }
    }

    std::string DialogueProbeText()
    {
        const std::scoped_lock l(lock);
        if (dialogueProbeLines.empty()) {
            return "No events yet. Select the existing 'report your post' topic (S-31), then hire a paid follower (S-32).";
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
        ProbeLog(std::format("S-33: MARK {}", a_note));
    }

}
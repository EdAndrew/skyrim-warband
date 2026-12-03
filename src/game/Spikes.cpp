#include "game/Spikes.h"

#include <cstdint>
#include <format>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace SW::Spikes
{
    namespace
    {
        std::mutex lock;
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
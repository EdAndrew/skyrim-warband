#include "game/FeeWaiver.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>

#include "core/Settings.h"
#include "game/GameForms.h"
#include "game/MemberResolver.h"
#include "game/Text.h"
#include "game/Warband.h"
#include "l10n/Localization.h"

namespace SW::Game::FeeWaiver
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        // Vanilla hire prices are a few hundred gold. Anything above this is some other expense.
        constexpr int  kMaxRefund = 2000;
        // The fee is taken 31-35 ms after the hire response ends (measured, docs/14 6.3).
        constexpr auto kTopicWindow = std::chrono::milliseconds(500);
        // Time for the hire script to make her a follower before we look at IsPlayerTeammate again.
        constexpr auto kSettleDelay = std::chrono::milliseconds(1200);
        constexpr auto kRepeatGuard = std::chrono::seconds(2);

        // Shared by event threads: guarded by `lock`.
        std::mutex        lock;
        RE::FormID        lastSpeaker{ 0 };
        Clock::time_point lastTopicEnd{};
        Clock::time_point lastHandled{};

        // Tracked from menu events (main thread) instead of asking the UI from an event thread.
        std::atomic<bool> barterOpen{ false };

        // Main thread, shortly after the fee was taken. This is the real test: a purchase, a meal or
        // training never makes the speaker a follower, and a stranger is never in our roster.
        void Resolve(RE::FormID a_speakerId, int a_gold)
        {
            if (!Settings::Get().feeWaiver) {
                return;
            }
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_speakerId);
            if (!actor || !actor->IsPlayerTeammate()) {
                logger::info("FeeWaiver: discarded {} gold (speaker is not following)", a_gold);
                return;
            }
            const auto  model = Warband::Get().GetModel();
            const auto* member = model ? MemberResolver::FindMember(*model, actor) : nullptr;
            if (!member || member->status != Domain::MemberStatus::Active) {
                logger::info("FeeWaiver: discarded {} gold (speaker is not a member)", a_gold);
                return;
            }
            auto* gold = RE::TESForm::LookupByID<RE::TESObjectMISC>(kGoldBase);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!gold || !player) {
                logger::error("FeeWaiver: gold or player form missing, refund skipped");
                return;
            }
            player->AddObjectToContainer(gold, nullptr, a_gold, nullptr);
            const auto name = Text::MemberName(*member);
            const auto message = L10n::Format("notify.feeWaived", { { "gold", std::to_string(a_gold) }, { "member", name } });
            RE::SendHUDMessage::ShowHUDMessage(message.c_str(), nullptr, false);
            logger::info("FeeWaiver: refunded {} gold for {} ({})", a_gold, member->id, name);
        }

        // Remember the speaker of the most recently chosen topic. A hire's gold event arrives ~35 ms after
        // kTopicEnd, which is more reliable than MenuTopicManager::lastTopicInfo (always empty then).
        class TopicSink final : public RE::BSTEventSink<RE::TESTopicInfoEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_event, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
            {
                using Type = RE::TESTopicInfoEvent::TopicInfoEventType;
                if (!a_event || a_event->type.get() != Type::kTopicEnd) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const RE::FormID speaker = a_event->speakerRef ? a_event->speakerRef->GetFormID() : 0;
                const std::scoped_lock l(lock);
                lastTopicEnd = Clock::now();
                lastSpeaker = speaker;
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class MenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event && std::string_view(a_event->menuName.c_str()) == "BarterMenu") {
                    barterOpen = a_event->opening;
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class ContainerSink final : public RE::BSTEventSink<RE::TESContainerChangedEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
            {
                if (!a_event || !Settings::Get().feeWaiver) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                // Hard pre-filter (docs/14 3.7): gold leaves the player and is destroyed, outside barter,
                // right after a topic was picked, and only once per conversation. Plain values only.
                if (a_event->baseObj != kGoldBase || a_event->oldContainer != kPlayerRef || a_event->newContainer != 0 || barterOpen) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (a_event->itemCount <= 0 || a_event->itemCount > kMaxRefund) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                RE::FormID speakerId = 0;
                {
                    const std::scoped_lock l(lock);
                    const auto             now = Clock::now();
                    if (lastSpeaker == 0 || now - lastTopicEnd > kTopicWindow || now - lastHandled < kRepeatGuard) {
                        return RE::BSEventNotifyControl::kContinue;
                    }
                    // This event is raised on the thread of the script that is taking the fee, before that
                    // script turns her into a follower, so the flag still holds the state "before". Reading it
                    // later, on the main thread, would race with the script and could see "after".
                    auto* actor = RE::TESForm::LookupByID<RE::Actor>(lastSpeaker);
                    if (!actor || !actor->GetActorBase() || actor->IsPlayerTeammate()) {
                        return RE::BSEventNotifyControl::kContinue;   // already following: not a re-hire
                    }
                    speakerId = lastSpeaker;
                    lastHandled = now;
                }
                const int gold = a_event->itemCount;
                logger::info("FeeWaiver: {} gold left the player during dialogue; checking shortly", gold);
                // Plain values only: nothing the engine owns is held by this thread.
                std::thread([speakerId, gold]() {
                    std::this_thread::sleep_for(kSettleDelay);
                    SKSE::GetTaskInterface()->AddTask([speakerId, gold]() { Resolve(speakerId, gold); });
                }).detach();
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        static TopicSink     topicSink;
        static MenuSink      menuSink;
        static ContainerSink containerSink;
        auto*                holder = RE::ScriptEventSourceHolder::GetSingleton();
        auto*                ui = RE::UI::GetSingleton();
        if (!holder || !ui) {
            logger::error("FeeWaiver: event sources unavailable");
            return;
        }
        holder->AddEventSink<RE::TESTopicInfoEvent>(&topicSink);
        holder->AddEventSink<RE::TESContainerChangedEvent>(&containerSink);
        ui->AddEventSink<RE::MenuOpenCloseEvent>(&menuSink);
        logger::info("FeeWaiver: installed (setting: {})", Settings::Get().feeWaiver);
    }
}

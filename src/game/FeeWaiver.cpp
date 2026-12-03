#include "game/FeeWaiver.h"

#include <chrono>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/Settings.h"
#include "domain/FormRef.h"
#include "game/FormLookup.h"
#include "game/Text.h"
#include "game/Warband.h"
#include "l10n/Localization.h"

namespace SW::Game::FeeWaiver
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        constexpr std::uint32_t kGoldBase = 0x0000000F;    // Gold001 (Skyrim.esm)
        constexpr std::uint32_t kPlayerRef = 0x00000014;   // player reference
        constexpr int           kMaxRefund = 2000;
        constexpr auto          kTopicWindow = std::chrono::milliseconds(500);   // measured: 31 / 35 ms
        constexpr auto          kSettleDelay = std::chrono::milliseconds(1200);  // wait for IsPlayerTeammate to flip
        constexpr auto          kRepeatGuard = std::chrono::seconds(2);

        struct Pending
        {
            int                            count{ 0 };
            RE::NiPointer<RE::TESObjectREFR> speaker;
            Clock::time_point              at{};
        };

        std::mutex                        lock;
        std::optional<Pending>            pending;
        RE::NiPointer<RE::TESObjectREFR>  lastSpeaker;
        Clock::time_point                 lastTopicEnd{};
        Clock::time_point                 lastHandled{};

        const Domain::Member* MemberFor(const Model& a_model, RE::TESNPC* a_base)
        {
            if (!a_base) {
                return nullptr;
            }
            for (const auto& m : a_model.roster.members) {
                for (const auto& ref : m.forms) {
                    LookupError error{};
                    if (auto* npc = Lookup<RE::TESNPC>(ref, error); npc && npc == a_base) {
                        return &m;
                    }
                }
            }
            return nullptr;
        }

        void ClearPending()
        {
            const std::scoped_lock l(lock);
            pending.reset();
        }

        // Main thread, ~1.2 s after the gold event. This is the real test: a purchase, a meal or
        // training never makes the speaker a teammate, and a non-member is never in our roster.
        void Resolve(Pending a_pending)
        {
            if (!Settings::Get().feeWaiver) {
                ClearPending();
                return;
            }
            auto* actor = a_pending.speaker ? a_pending.speaker->As<RE::Actor>() : nullptr;
            if (!actor || !actor->IsPlayerTeammate()) {
                logger::info("FeeWaiver: discarded {} gold (speaker is not following)", a_pending.count);
                ClearPending();
                return;
            }
            const auto model = Warband::Get().GetModel();
            const auto* member = model ? MemberFor(*model, actor->GetActorBase()) : nullptr;
            if (!member || member->status != Domain::MemberStatus::Active) {
                logger::info("FeeWaiver: discarded {} gold (speaker is not a member)", a_pending.count);
                ClearPending();
                return;
            }
            auto* gold = RE::TESForm::LookupByID<RE::TESObjectMISC>(kGoldBase);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!gold || !player) {
                logger::error("FeeWaiver: gold or player form missing, refund skipped");
                ClearPending();
                return;
            }
            player->AddObjectToContainer(gold, nullptr, a_pending.count, nullptr);
            const auto message = L10n::Format("notify.feeWaived",
                { { "gold", std::to_string(a_pending.count) }, { "member", Text::MemberName(*member) } });
            RE::SendHUDMessage::ShowHUDMessage(message.c_str(), nullptr, false);
            logger::info("FeeWaiver: refunded {} gold for {} ({})", a_pending.count, member->id, Text::MemberName(*member));
            ClearPending();
        }

        // Remember the speaker of the most recently chosen topic. A hire's gold event arrives ~35 ms
        // after kTopicEnd, so this is more reliable than MenuTopicManager::lastTopicInfo (always 0).
        class TopicSink final : public RE::BSTEventSink<RE::TESTopicInfoEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_event, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
            {
                if (!a_event || a_event->type.underlying() != 1) {   // kTopicEnd
                    return RE::BSEventNotifyControl::kContinue;
                }
                const std::scoped_lock l(lock);
                lastTopicEnd = Clock::now();
                lastSpeaker = a_event->speakerRef;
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
                // right after a topic was picked, and only once per conversation.
                if (a_event->baseObj != kGoldBase || a_event->oldContainer != kPlayerRef || a_event->newContainer != 0) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (a_event->itemCount <= 0 || a_event->itemCount > kMaxRefund) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen("BarterMenu")) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                Pending next;
                {
                    const std::scoped_lock l(lock);
                    const auto            now = Clock::now();
                    if (now - lastTopicEnd > kTopicWindow || !lastSpeaker) {
                        return RE::BSEventNotifyControl::kContinue;
                    }
                    if (now - lastHandled < kRepeatGuard) {
                        return RE::BSEventNotifyControl::kContinue;
                    }
                    auto* actor = lastSpeaker->As<RE::Actor>();
                    if (!actor || !actor->GetActorBase() || actor->IsPlayerTeammate()) {
                        return RE::BSEventNotifyControl::kContinue;   // already following: not a re-hire
                    }
                    next = Pending{ a_event->itemCount, lastSpeaker, now };
                    pending = next;
                    lastHandled = now;
                }
                logger::info("FeeWaiver: {} gold left the player during dialogue; checking shortly", next.count);
                // IsPlayerTeammate flips after the hire dialogue closes, so settle on the main thread.
                std::thread([p = next]() {
                    std::this_thread::sleep_for(kSettleDelay);
                    SKSE::GetTaskInterface()->AddTask([p]() { Resolve(p); });
                }).detach();
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        static TopicSink     topicSink;
        static ContainerSink containerSink;
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESTopicInfoEvent>(&topicSink);
            holder->AddEventSink<RE::TESContainerChangedEvent>(&containerSink);
            logger::info("FeeWaiver: installed (setting: {})", Settings::Get().feeWaiver);
        } else {
            logger::error("FeeWaiver: no script event source holder");
        }
    }
}

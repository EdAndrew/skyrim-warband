#include "game/DialogueWatch.h"

#include <chrono>
#include <format>
#include <string>
#include <unordered_set>

#include "core/Json.h"
#include "core/Paths.h"
#include "domain/Commands.h"
#include "domain/FormRef.h"
#include "domain/MemberId.h"
#include "game/Candidates.h"
#include "game/FormLookup.h"
#include "game/MemberResolver.h"
#include "game/Text.h"
#include "game/Warband.h"
#include "l10n/Localization.h"

namespace SW::Game::DialogueWatch
{
    namespace
    {
        // Every response of the join topic. The generator names them INFO:SW_JoinTopic:<key>, so a
        // future personal line (an identity-specific answer) is picked up without a code change.
        constexpr std::string_view kJoinInfoPrefix = "INFO:SW_JoinTopic:";
        constexpr auto             kRepeatGuard = std::chrono::seconds(2);

        std::unordered_set<RE::FormID> joinInfos;   // written once in Install, read-only afterwards

        // Main thread only.
        RE::FormID                            lastActor{ 0 };
        std::chrono::steady_clock::time_point lastEnlist{};

        // The generated ESP is an ESL: the runtime form ID is the local ID plus the plugin's runtime
        // base. Look the records up instead of hardcoding the 0xFE04 prefix.
        std::unordered_set<RE::FormID> ResolveJoinInfos()
        {
            std::unordered_set<RE::FormID> out;
            const auto                     forms = Json::Read(Paths::DataDir() / "esp_forms.json");
            if (!forms || !forms->contains("forms")) {
                logger::error("DialogueWatch: esp_forms.json missing");
                return out;
            }
            const auto plugin = forms->value("plugin", std::string{ "SkyrimWarband.esp" });
            for (const auto& [edid, idText] : (*forms)["forms"].items()) {
                if (!edid.starts_with(kJoinInfoPrefix) || !idText.is_string()) {
                    continue;
                }
                const auto ref = Domain::FormRef::Parse(plugin + "|" + idText.get<std::string>());
                LookupError error{};
                if (auto* info = ref ? Lookup<RE::TESTopicInfo>(*ref, error) : nullptr) {
                    out.insert(info->GetFormID());
                } else {
                    logger::error("DialogueWatch: {} lookup failed ({})", edid, ToString(error));
                }
            }
            return out;
        }

        void Notify(std::string_view a_key)
        {
            RE::SendHUDMessage::ShowHUDMessage(L10n::T(a_key), nullptr, false);
        }

        // Main thread. The topic is data-only, so the engine decided who sees it; everything the engine
        // cannot express (people only, not enlisted twice) is checked here.
        void Enlist(RE::FormID a_actorId)
        {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_actorId);
            if (!actor || !actor->GetActorBase() || !actor->IsPlayerTeammate()) {
                return;
            }
            if (!MemberResolver::IsNpc(actor)) {
                logger::info("DialogueWatch: {:08X} is not a person, not enlisted", a_actorId);
                Notify("notify.joinNotPerson");
                return;
            }
            // One selection can raise the event more than once; ignore rapid repeats of the same actor.
            const auto now = std::chrono::steady_clock::now();
            if (a_actorId == lastActor && now - lastEnlist < kRepeatGuard) {
                return;
            }
            lastActor = a_actorId;
            lastEnlist = now;

            const auto model = Warband::Get().GetModel();
            if (!model) {
                return;
            }
            if (const auto* member = MemberResolver::FindMember(*model, actor)) {
                if (member->status == Domain::MemberStatus::Active) {
                    logger::info("DialogueWatch: {} is already in the warband", member->id);
                    return;
                }
                Warband::Get().Submit(Domain::EnlistCmd{ member->id, std::nullopt, "dialogue" });
                logger::info("DialogueWatch: enlisted existing member {}", member->id);
                return;
            }

            // Not in the roster: a new member, identified by a form that survives a reload.
            const char*       display = actor->GetDisplayFullName();
            const std::string name = display && *display ? display : "Follower";
            const auto        form = MemberResolver::StableFormOf(actor);

            // Base-game NPCs have an English name on record; mod NPCs only have the game's own name.
            const auto english = form ? Candidates::EnglishNameOf(form->ToString()) : std::string{};

            Domain::Member m;
            if (form) {
                m.forms.push_back(*form);
            }
            m.name = english.empty() ? name : english;
            m.nameZh = name;   // shown in a Chinese interface
            m.id = Domain::MakeMemberId(model->roster, m.name, form ? form->localId : actor->GetActorBase()->GetLocalFormID());
            m.bio = L10n::Format("cand.bio", { { "plugin", form ? form->plugin : "?"s } });
            Warband::Get().Submit(Domain::EnlistCmd{ "", m, "dialogue" });
            logger::info("DialogueWatch: enlisted new member {} ({}, form {})", m.id, m.name, form ? form->ToString() : "none");
        }

        class TopicSink final : public RE::BSTEventSink<RE::TESTopicInfoEvent>
        {
        public:
            // Raised on whichever thread runs the dialogue: look at plain values only, then hand the
            // actor's form id to the main thread.
            RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_event, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
            {
                using Type = RE::TESTopicInfoEvent::TopicInfoEventType;
                if (!a_event || a_event->type.get() != Type::kTopicEnd || !joinInfos.contains(a_event->topicInfoFormID)) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const RE::FormID actorId = a_event->speakerRef ? a_event->speakerRef->GetFormID() : 0;
                if (actorId != 0) {
                    SKSE::GetTaskInterface()->AddTask([actorId]() { Enlist(actorId); });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        static TopicSink sink;
        joinInfos = ResolveJoinInfos();
        if (joinInfos.empty()) {
            return;
        }
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESTopicInfoEvent>(&sink);
            logger::info("DialogueWatch: installed, {} join response(s)", joinInfos.size());
        } else {
            logger::error("DialogueWatch: no script event source holder");
        }
    }
}

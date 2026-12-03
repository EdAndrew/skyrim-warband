#include "game/DialogueWatch.h"

#include <cctype>
#include <chrono>
#include <format>
#include <mutex>
#include <string>

#include "core/Json.h"
#include "core/Paths.h"
#include "domain/Commands.h"
#include "domain/FormRef.h"
#include "game/FormLookup.h"
#include "game/Warband.h"

namespace SW::Game::DialogueWatch
{
    namespace
    {
        constexpr const char* kJoinInfoKey = "INFO:SW_JoinTopic:join.accept";

        std::uint32_t                         joinInfoId{ 0 };
        std::mutex                            lock;
        RE::FormID                            lastActor{ 0 };
        std::chrono::steady_clock::time_point lastEnlist{};

        // The generated ESP is an ESL: the runtime form ID is the local ID plus the plugin's
        // runtime base. Look the record up instead of hardcoding the 0xFE04 prefix.
        std::uint32_t ResolveJoinInfo()
        {
            const auto forms = Json::Read(Paths::DataDir() / "esp_forms.json");
            if (!forms || !forms->contains("forms")) {
                logger::error("DialogueWatch: esp_forms.json missing");
                return 0;
            }
            const auto& map = (*forms)["forms"];
            if (!map.contains(kJoinInfoKey) || !map[kJoinInfoKey].is_string()) {
                logger::error("DialogueWatch: {} missing from esp_forms.json", kJoinInfoKey);
                return 0;
            }
            const auto plugin = forms->value("plugin", std::string{ "SkyrimWarband.esp" });
            const auto ref = Domain::FormRef::Parse(plugin + "|" + map[kJoinInfoKey].get<std::string>());
            LookupError error{};
            auto*       info = ref ? Lookup<RE::TESTopicInfo>(*ref, error) : nullptr;
            if (!info) {
                logger::error("DialogueWatch: join INFO lookup failed ({})", ToString(error));
                return 0;
            }
            return info->GetFormID();
        }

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

        std::string MakeId(const Model& a_model, std::string_view a_name, std::uint32_t a_localId)
        {
            std::string id;
            for (const char ch : a_name) {
                const auto c = static_cast<unsigned char>(ch);
                if (c < 128 && std::isalnum(c)) {
                    id += static_cast<char>(std::tolower(c));
                }
            }
            if (id.empty()) {
                id = std::format("npc{:06x}", a_localId);
            }
            std::string unique = id;
            for (int n = 2; a_model.roster.FindMember(unique); ++n) {
                unique = id + std::to_string(n);
            }
            return unique;
        }

        void Enlist(RE::Actor* a_actor)
        {
            if (!a_actor || !a_actor->IsPlayerTeammate()) {
                return;
            }
            // The topic can fire several times in one conversation; ignore rapid repeats of the same actor.
            {
                const std::scoped_lock l(lock);
                const auto            now = std::chrono::steady_clock::now();
                if (a_actor->GetFormID() == lastActor && now - lastEnlist < std::chrono::seconds(2)) {
                    return;
                }
                lastActor = a_actor->GetFormID();
                lastEnlist = now;
            }
            const auto model = Warband::Get().GetModel();
            if (!model) {
                return;
            }
            auto*       base = a_actor->GetActorBase();
            const char* display = a_actor->GetDisplayFullName();
            const std::string name = display ? display : (base && base->GetName() ? base->GetName() : "Follower");

            if (const auto* member = MemberFor(*model, base)) {
                if (member->status == Domain::MemberStatus::Active) {
                    logger::info("DialogueWatch: {} is already in the warband", member->id);
                    return;
                }
                Warband::Get().Submit(Domain::EnlistCmd{ member->id });
                logger::info("DialogueWatch: enlisted existing member {}", member->id);
                return;
            }

            Domain::Member m;
            std::uint32_t  localId = 0;
            if (base) {
                localId = base->GetLocalFormID();
                if (auto* file = base->GetFile(0)) {
                    m.forms.push_back(Domain::FormRef{ std::string(file->GetFilename()), localId });
                }
            }
            m.id = MakeId(*model, name, localId);
            m.name = name;
            m.nameZh = name;   // a Chinese game shows the in-game name as-is
            m.bio = std::format("Joined in dialogue from {}.", m.forms.empty() ? "unknown plugin" : m.forms.front().plugin);
            Warband::Get().Submit(Domain::EnlistCmd{ "", m });
            logger::info("DialogueWatch: enlisted new member {} ({})", m.id, m.name);
        }

        class TopicSink final : public RE::BSTEventSink<RE::TESTopicInfoEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_event, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
            {
                if (!a_event || joinInfoId == 0) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (a_event->type.underlying() != 1) {   // kTopicEnd: the player has picked this response
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (a_event->topicInfoFormID != joinInfoId) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                auto* ref = a_event->speakerRef.get();
                auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                // HasKeyword(ActorTypeNPC) is done here instead of in the ESP: no verified CTDA
                // function index for it, and this also lets us handle follower-framework special cases.
                if (!actor || !actor->GetActorBase()) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                Enlist(actor);
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        static TopicSink sink;
        joinInfoId = ResolveJoinInfo();
        if (!joinInfoId) {
            return;
        }
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESTopicInfoEvent>(&sink);
            logger::info("DialogueWatch: installed, join INFO = 0x{:08X}", joinInfoId);
        } else {
            logger::error("DialogueWatch: no script event source holder");
        }
    }
}

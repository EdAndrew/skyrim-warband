#include "DevTools.h"

#include "Localization.h"

namespace SW::DevTools
{
    namespace
    {
        enum class Outcome
        {
            None,
            NotInGame,
            NoFaction,
            NoNpc,
            NoActor,
            Member,
            NotMember,
            Added,
            Removed
        };

        struct Result
        {
            Outcome        outcome{ Outcome::None };
            std::string    actorName;
            std::string    factionName;
            std::int32_t   rank{ 0 };
            FactionRequest request{};
        };

        std::mutex resultLock;
        Result     lastResult;

        RE::Actor* FindLoadedActor(const RE::TESNPC* a_npc)
        {
            RE::Actor* found = nullptr;
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                lists->ForEachHighActor([&](RE::Actor* a_actor) {
                    if (a_actor && a_actor->GetActorBase() == a_npc) {
                        found = a_actor;
                        return RE::BSContainer::ForEachResult::kStop;
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            return found;
        }

        // Runs on the main thread.
        Result Execute(const FactionRequest& a_request)
        {
            Result result;
            result.request = a_request;

            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->GetParentCell()) {
                result.outcome = Outcome::NotInGame;
                return result;
            }

            auto* data = RE::TESDataHandler::GetSingleton();
            auto* faction = data ? data->LookupForm<RE::TESFaction>(a_request.factionId, a_request.factionPlugin) : nullptr;
            if (!faction) {
                result.outcome = Outcome::NoFaction;
                return result;
            }
            result.factionName = faction->GetName();
            if (result.factionName.empty()) {
                result.factionName = std::format("{:08X}", faction->GetFormID());
            }

            auto* npc = data->LookupForm<RE::TESNPC>(a_request.npcId, a_request.npcPlugin);
            if (!npc) {
                result.outcome = Outcome::NoNpc;
                return result;
            }
            result.actorName = npc->GetName();

            auto* actor = FindLoadedActor(npc);
            if (!actor) {
                result.outcome = Outcome::NoActor;
                return result;
            }

            switch (a_request.action) {
            case Action::Add:
                actor->AddToFaction(faction, a_request.rank);
                result.outcome = Outcome::Added;
                result.rank = a_request.rank;
                break;
            case Action::Remove:
                actor->RemoveFromFaction(faction);
                result.outcome = Outcome::Removed;
                break;
            case Action::Check:
                if (actor->IsInFaction(faction)) {
                    result.outcome = Outcome::Member;
                    result.rank = actor->GetFactionRank(faction, false);
                } else {
                    result.outcome = Outcome::NotMember;
                }
                break;
            }
            return result;
        }

        std::string Hex(RE::FormID a_id) { return std::format("{:06X}", a_id); }
    }

    void Submit(FactionRequest a_request)
    {
        SKSE::GetTaskInterface()->AddTask([request = std::move(a_request)]() {
            auto result = Execute(request);
            logger::info("DevTools faction test: action={} outcome={} actor='{}' faction='{}' rank={}",
                static_cast<int>(request.action),
                static_cast<int>(result.outcome),
                result.actorName,
                result.factionName,
                result.rank);
            const std::scoped_lock lock(resultLock);
            lastResult = std::move(result);
        });
    }

    std::string DescribeLastResult()
    {
        Result result;
        {
            const std::scoped_lock lock(resultLock);
            result = lastResult;
        }

        const auto& request = result.request;
        switch (result.outcome) {
        case Outcome::None:
            return L10n::T("dev.status.idle");
        case Outcome::NotInGame:
            return L10n::T("dev.err.notInGame");
        case Outcome::NoFaction:
            return L10n::Format("dev.err.faction", { { "id", Hex(request.factionId) }, { "plugin", request.factionPlugin } });
        case Outcome::NoNpc:
            return L10n::Format("dev.err.npc", { { "id", Hex(request.npcId) }, { "plugin", request.npcPlugin } });
        case Outcome::NoActor:
            return L10n::Format("dev.err.actor", { { "name", result.actorName } });
        case Outcome::Member:
            return L10n::Format("dev.result.member", { { "name", result.actorName }, { "faction", result.factionName }, { "rank", std::to_string(result.rank) } });
        case Outcome::NotMember:
            return L10n::Format("dev.result.notMember", { { "name", result.actorName }, { "faction", result.factionName } });
        case Outcome::Added:
            return L10n::Format("dev.result.added", { { "name", result.actorName }, { "faction", result.factionName }, { "rank", std::to_string(result.rank) } });
        case Outcome::Removed:
            return L10n::Format("dev.result.removed", { { "name", result.actorName }, { "faction", result.factionName } });
        }
        return {};
    }
}

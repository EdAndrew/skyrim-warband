#include "game/DevTools.h"

#include "game/BaseFormFactions.h"
#include "game/FormLookup.h"
#include "l10n/Localization.h"

namespace SW::DevTools
{
    namespace
    {
        enum class Outcome
        {
            None,
            NotInGame,
            FactionPluginMissing,
            FactionMissing,
            NpcPluginMissing,
            NpcMissing,
            Done
        };

        struct Result
        {
            Outcome        outcome{ Outcome::None };
            FactionRequest request{};
            std::string    actorName;
            std::string    factionName;
            bool           actorLoaded{ false };
            bool           actorMember{ false };
            std::int32_t   actorRank{ 0 };
            bool           baseMember{ false };
            std::int32_t   baseRank{ 0 };
            bool           templated{ false };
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

            Game::LookupError error{};
            auto* faction = Game::Lookup<RE::TESFaction>(a_request.faction, error);
            if (!faction) {
                result.outcome = error == Game::LookupError::PluginNotLoaded ? Outcome::FactionPluginMissing : Outcome::FactionMissing;
                return result;
            }
            result.factionName = faction->GetName();
            if (result.factionName.empty()) {
                result.factionName = a_request.faction.ToString();
            }

            auto* npc = Game::Lookup<RE::TESNPC>(a_request.npc, error);
            if (!npc) {
                result.outcome = error == Game::LookupError::PluginNotLoaded ? Outcome::NpcPluginMissing : Outcome::NpcMissing;
                return result;
            }
            result.actorName = npc->GetName();
            result.templated = Game::BaseFormFactions::UsesTemplateFactions(npc);

            auto* actor = FindLoadedActor(npc);
            switch (a_request.action) {
            case Action::AddActor:
                if (actor) {
                    actor->AddToFaction(faction, a_request.rank);
                }
                break;
            case Action::RemoveActor:
                if (actor) {
                    actor->RemoveFromFaction(faction);
                }
                break;
            case Action::AddBase:
                Game::BaseFormFactions::Inject(npc, faction, a_request.rank);
                break;
            case Action::RemoveBase:
                Game::BaseFormFactions::Remove(npc, faction);
                break;
            case Action::Check:
                break;
            }

            if (const auto rank = Game::BaseFormFactions::RankIn(npc, faction)) {
                result.baseMember = true;
                result.baseRank = *rank;
            }
            if (actor) {
                result.actorLoaded = true;
                result.actorMember = actor->IsInFaction(faction);
                result.actorRank = result.actorMember ? actor->GetFactionRank(faction, false) : 0;
            }
            result.outcome = Outcome::Done;
            return result;
        }

        std::string YesNo(bool a_value) { return L10n::T(a_value ? "dev.yes" : "dev.no"); }
    }

    void Submit(FactionRequest a_request)
    {
        SKSE::GetTaskInterface()->AddTask([request = std::move(a_request)]() {
            auto result = Execute(request);
            logger::info("DevTools: action={} outcome={} npc={} faction={} actorLoaded={} actorMember={} actorRank={} baseMember={} baseRank={} templated={}",
                static_cast<int>(request.action), static_cast<int>(result.outcome),
                request.npc.ToString(), request.faction.ToString(),
                result.actorLoaded, result.actorMember, result.actorRank,
                result.baseMember, result.baseRank, result.templated);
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
        case Outcome::FactionPluginMissing:
            return L10n::Format("dev.err.pluginMissing", { { "plugin", request.faction.plugin } });
        case Outcome::FactionMissing:
            return L10n::Format("dev.err.faction", { { "ref", request.faction.ToString() } });
        case Outcome::NpcPluginMissing:
            return L10n::Format("dev.err.pluginMissing", { { "plugin", request.npc.plugin } });
        case Outcome::NpcMissing:
            return L10n::Format("dev.err.npc", { { "ref", request.npc.ToString() } });
        case Outcome::Done:
            break;
        }

        std::string text = L10n::Format("dev.result.header", { { "name", result.actorName }, { "faction", result.factionName } });
        text += "\n";
        text += L10n::Format("dev.result.base", { { "member", YesNo(result.baseMember) }, { "rank", std::to_string(result.baseRank) } });
        text += "\n";
        if (result.actorLoaded) {
            text += L10n::Format("dev.result.actor", { { "member", YesNo(result.actorMember) }, { "rank", std::to_string(result.actorRank) } });
        } else {
            text += L10n::T("dev.result.actorNotLoaded");
        }
        if (result.templated) {
            text += "\n";
            text += L10n::T("dev.result.templated");
        }
        return text;
    }
}

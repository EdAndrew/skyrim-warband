#include "game/BaseFormFactions.h"

#include "core/Json.h"
#include "core/Paths.h"

namespace SW::Game::BaseFormFactions
{
    namespace
    {
        std::mutex               spikeLock;
        std::vector<SpikeResult> spikeResults;
    }

    Change Inject(RE::TESNPC* a_npc, RE::TESFaction* a_faction, std::int8_t a_rank)
    {
        for (auto& entry : a_npc->factions) {
            if (entry.faction == a_faction) {
                if (entry.rank == a_rank) {
                    return Change::Unchanged;
                }
                entry.rank = a_rank;
                return Change::Updated;
            }
        }
        RE::FACTION_RANK entry{};
        entry.faction = a_faction;
        entry.rank = a_rank;
        a_npc->factions.push_back(entry);
        return Change::Added;
    }

    bool Remove(RE::TESNPC* a_npc, const RE::TESFaction* a_faction)
    {
        auto& list = a_npc->factions;
        for (auto it = list.begin(); it != list.end(); ++it) {
            if (it->faction == a_faction) {
                list.erase(it);
                return true;
            }
        }
        return false;
    }

    std::optional<std::int8_t> RankIn(const RE::TESNPC* a_npc, const RE::TESFaction* a_faction)
    {
        for (const auto& entry : a_npc->factions) {
            if (entry.faction == a_faction) {
                return entry.rank;
            }
        }
        return std::nullopt;
    }

    bool UsesTemplateFactions(const RE::TESNPC* a_npc)
    {
        return a_npc->baseTemplateForm != nullptr &&
               a_npc->actorData.templateUseFlags.all(RE::ACTOR_BASE_DATA::TEMPLATE_USE_FLAG::kFactions);
    }

    void RunSpikeInjection(std::string_view a_phase)
    {
        logger::info("S-10: injection pass ({})", a_phase);
        std::vector<SpikeResult> results;

        const auto path = Paths::DataDir() / "dev" / "base_form_injection.json";
        auto       json = Json::Read(path);
        if (!json || !json->contains("entries")) {
            logger::info("S-10: {} not found, nothing to inject", path.string());
        } else {
            for (const auto& item : (*json)["entries"]) {
                SpikeResult result;
                result.entry.label = item.value("label", "");
                const auto faction = Domain::FormRef::Parse(item.value("faction", ""));
                const auto npc = Domain::FormRef::Parse(item.value("npc", ""));
                if (!faction || !npc) {
                    logger::error("S-10: invalid entry '{}'", result.entry.label);
                    continue;
                }
                result.entry.faction = *faction;
                result.entry.npc = *npc;
                result.entry.rank = static_cast<std::int8_t>(item.value("rank", 0));

                auto* factionForm = Lookup<RE::TESFaction>(*faction, result.factionError);
                auto* npcForm = Lookup<RE::TESNPC>(*npc, result.npcError);
                if (npcForm) {
                    result.npcName = npcForm->GetName();
                    result.templated = UsesTemplateFactions(npcForm);
                }
                if (factionForm && npcForm) {
                    const auto change = Inject(npcForm, factionForm, result.entry.rank);
                    result.applied = true;
                    logger::info("S-10 [{}]: {} ({}) <- {} rank {}: {}{}", a_phase,
                        result.entry.label, npc->ToString(), faction->ToString(), result.entry.rank,
                        change == Change::Added ? "added" : change == Change::Updated ? "updated" : "unchanged",
                        result.templated ? " [uses template factions]" : "");
                } else {
                    logger::warn("S-10 [{}]: {} skipped (faction: {}, npc: {})", a_phase, result.entry.label,
                        ToString(result.factionError), ToString(result.npcError));
                }
                results.push_back(std::move(result));
            }
        }

        const std::scoped_lock lock(spikeLock);
        spikeResults = std::move(results);
    }

    std::vector<SpikeResult> SpikeResults()
    {
        const std::scoped_lock lock(spikeLock);
        return spikeResults;
    }
}
#include "game/StationSync.h"

#include "core/Json.h"
#include "core/Paths.h"
#include "domain/FormRef.h"
#include "game/FormLookup.h"

namespace SW::Game::StationSync
{
    namespace
    {
        constexpr int           kSlots = 48;
        constexpr std::uint32_t kMarkerAliasBase = 100;   // slot i: member alias i, marker alias 100 + i
        constexpr RE::FormID    kXMarker = 0x0000003B;    // Skyrim.esm XMarker
        std::uint32_t           parking = 0;
        std::vector<RE::Actor*> lastFilled(kSlots, nullptr);
        std::vector<std::uint32_t> lastMarker(kSlots, 0);   // marker each slot pointed at after the previous Apply

        RE::TESQuest* Quest()
        {
            static RE::TESQuest* quest = [] () -> RE::TESQuest* {
                const auto forms = Json::Read(Paths::DataDir() / "esp_forms.json");
                if (!forms || !forms->contains("forms")) {
                    return nullptr;
                }
                const std::string plugin = forms->value("plugin", std::string("SkyrimWarband.esp"));
                const auto&       map = (*forms)["forms"];
                const auto        it = map.find("SW_StationQuest");
                if (it == map.end() || !it->is_string()) {
                    logger::error("Stations: SW_StationQuest missing from esp_forms.json");
                    return nullptr;
                }
                const auto  ref = Domain::FormRef::Parse(plugin + "|" + it->get<std::string>());
                LookupError error{};
                auto*       q = ref ? Lookup<RE::TESQuest>(*ref, error) : nullptr;
                if (!q) {
                    logger::error("Stations: SW_StationQuest not found");
                }
                return q;
            }();
            if (quest && !quest->IsRunning()) {
                const bool started = quest->Start();
                logger::info("Stations: SW_StationQuest started ({})", started);
            }
            return quest;
        }

        RE::BGSRefAlias* Alias(RE::TESQuest* a_quest, std::uint32_t a_id)
        {
            for (auto* alias : a_quest->aliases) {
                if (alias && alias->aliasID == a_id) {
                    return skyrim_cast<RE::BGSRefAlias*>(alias);
                }
            }
            return nullptr;
        }

        RE::TESObjectREFR* Ref(std::uint32_t a_id)
        {
            return a_id ? RE::TESForm::LookupByID<RE::TESObjectREFR>(a_id) : nullptr;
        }

        MarkerInfo Info(RE::TESObjectREFR* a_ref)
        {
            MarkerInfo info;
            info.formId = a_ref->GetFormID();
            if (auto* location = a_ref->GetCurrentLocation(); location && location->GetName()) {
                info.location = location->GetName();
            }
            if (auto* cell = a_ref->GetParentCell()) {
                info.cell = cell->GetName() && *cell->GetName() ? cell->GetName() : cell->GetFormEditorID();
            }
            const auto pos = a_ref->GetPosition();
            info.x = pos.x;
            info.y = pos.y;
            info.z = pos.z;
            return info;
        }
    }

    int SlotCount() { return kSlots; }

    std::optional<MarkerInfo> CreateMarkerAtPlayer()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
        if (!player || !base) {
            return std::nullopt;
        }
        const auto ref = player->PlaceObjectAtMe(base, true);
        if (!ref) {
            logger::error("Stations: PlaceObjectAtMe failed");
            return std::nullopt;
        }
        auto info = Info(ref.get());
        logger::info("Stations: marker {:08X} created at {} / {} ({:.0f}, {:.0f}, {:.0f})", info.formId, info.location, info.cell, info.x, info.y, info.z);
        return info;
    }

    bool MoveMarkerToPlayer(std::uint32_t a_marker, MarkerInfo* a_info)
    {
        auto* ref = Ref(a_marker);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!ref || !player) {
            return false;
        }
        ref->MoveTo(player);
        if (a_info) {
            *a_info = Info(ref);
        }
        return true;
    }

    std::optional<MarkerInfo> Describe(std::uint32_t a_marker)
    {
        auto* ref = Ref(a_marker);
        return ref ? std::optional<MarkerInfo>(Info(ref)) : std::nullopt;
    }

    void DeleteMarker(std::uint32_t a_marker)
    {
        if (auto* ref = Ref(a_marker)) {
            ref->Disable();
            ref->SetDelete(true);
        }
    }

    void MovePlayerTo(std::uint32_t a_marker)
    {
        auto* ref = Ref(a_marker);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (ref && player) {
            player->MoveTo(ref);
        }
    }

    std::uint32_t ParkingMarker()
    {
        if (!Ref(parking)) {
            if (const auto info = CreateMarkerAtPlayer()) {
                parking = info->formId;
                logger::info("Stations: parking marker {:08X}", parking);
            }
        }
        return parking;
    }

    void SetParkingMarker(std::uint32_t a_marker) { parking = a_marker; }

    void ResyncSlots()
    {
        lastFilled.assign(kSlots, nullptr);
        auto* quest = Quest();
        if (!quest) {
            return;
        }
        for (int i = 0; i < kSlots; ++i) {
            if (auto* alias = Alias(quest, static_cast<std::uint32_t>(i))) {
                lastFilled[i] = alias->GetActorReference();
            }
        }
    }

    ApplyResult Apply(const std::vector<Posting>& a_postings)
    {
        ApplyResult result;
        auto*       quest = Quest();
        if (!quest) {
            for (const auto& p : a_postings) {
                result.skipped.push_back(p.member);
            }
            return result;
        }
        auto* park = Ref(ParkingMarker());
        int   slot = 0;
        std::vector<RE::Actor*> filled(kSlots, nullptr);
        std::vector<std::uint32_t> markers(kSlots, 0);
        for (const auto& p : a_postings) {
            auto* marker = Ref(p.marker);
            if (!p.actor || !marker || slot >= kSlots) {
                result.skipped.push_back(p.member);
                continue;
            }
            auto* member = Alias(quest, static_cast<std::uint32_t>(slot));
            auto* mark = Alias(quest, kMarkerAliasBase + slot);
            if (!member || !mark) {
                result.skipped.push_back(p.member);
                continue;
            }
            mark->ForceRefTo(marker);
            member->ForceRefTo(p.actor);
            filled[slot] = p.actor;
            markers[slot] = p.marker;
            ++slot;
            ++result.filled;
        }
        for (int i = slot; i < kSlots; ++i) {
            auto* member = Alias(quest, static_cast<std::uint32_t>(i));
            auto* mark = Alias(quest, kMarkerAliasBase + i);
            if (park && member && member->GetReference() && member->GetReference() != park) {
                member->ForceRefTo(park);
                ++result.parked;
            }
            if (park && mark && mark->GetReference() != park) {
                mark->ForceRefTo(park);
            }
        }
        // A running package keeps the location it resolved when it started, so swapping the marker alias is not
        // enough: reset the AI of everyone whose slot now holds another actor or points at another marker.
        // Slots that did not change are only re-evaluated.
        int reset = 0;
        for (int i = 0; i < kSlots; ++i) {
            const bool changed = lastFilled[i] != filled[i] || lastMarker[i] != markers[i];
            if (lastFilled[i] && lastFilled[i] != filled[i]) {
                lastFilled[i]->EvaluatePackage(true, true);   // lost the slot: back to her own AI
            }
            if (filled[i]) {
                filled[i]->EvaluatePackage(true, changed);
                if (changed) {
                    ++reset;
                    logger::info("Stations: slot {} {} -> marker {:08X} (AI reset)", i, filled[i]->GetName(), markers[i]);
                }
            }
        }
        lastFilled = std::move(filled);
        lastMarker = std::move(markers);
        result.reset = reset;
        logger::info("Stations: {} posted, {} slots parked, {} skipped", result.filled, result.parked, result.skipped.size());
        return result;
    }

    SlotInfo Slot(int a_index)
    {
        SlotInfo info;
        auto*    quest = Quest();
        if (!quest || a_index < 0 || a_index >= kSlots) {
            return info;
        }
        const auto park = Ref(parking);
        if (auto* member = Alias(quest, static_cast<std::uint32_t>(a_index))) {
            if (auto* ref = member->GetReference(); ref && ref != park) {
                info.actor = ref->As<RE::Actor>();
            }
        }
        if (auto* mark = Alias(quest, kMarkerAliasBase + a_index)) {
            if (auto* ref = mark->GetReference(); ref && ref != park) {
                info.marker = ref;
            }
        }
        return info;
    }

    RE::Actor* ActorOf(const std::vector<RE::TESNPC*>& a_npcs)
    {
        for (auto* npc : a_npcs) {
            if (auto* actor = npc ? npc->GetUniqueActor() : nullptr) {
                return actor;
            }
        }
        // fall back to a loaded actor whose base matches
        RE::Actor* found = nullptr;
        if (auto* lists = RE::ProcessLists::GetSingleton()) {
            lists->ForEachHighActor([&](RE::Actor* a) {
                if (a && std::ranges::find(a_npcs, a->GetActorBase()) != a_npcs.end()) {
                    found = a;
                    return RE::BSContainer::ForEachResult::kStop;
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
        }
        return found;
    }

    std::string Status(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return "no actor";
        }
        int slot = -1;
        for (int i = 0; i < kSlots; ++i) {
            if (lastFilled[i] == a_actor) slot = i;
        }
        std::string package = "-";
        if (auto* p = a_actor->GetCurrentPackage()) {
            const char* edid = p->GetFormEditorID();
            package = edid && *edid ? std::string(edid) : std::format("{:08X}", p->GetFormID());
        }
        return std::format("{}: slot {}, package {}, teammate {}, loaded {}", a_actor->GetName(), slot, package, a_actor->IsPlayerTeammate(), a_actor->Is3DLoaded());
    }
}
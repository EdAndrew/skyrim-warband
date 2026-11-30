#include "game/Spikes.h"

#include "domain/FormRef.h"
#include "game/BaseFormFactions.h"
#include "game/FormLookup.h"

namespace SW::Spikes
{
    namespace
    {
        constexpr std::uint32_t kUniqueId = 'SWBD';
        constexpr std::uint32_t kSpikeRecord = 'SPK1';
        constexpr std::uint32_t kSpikeVersion = 1;

        std::mutex   lock;
        CoSaveStatus status;

        std::string MakePayload(int a_counter)
        {
            auto* calendar = RE::Calendar::GetSingleton();
            const float days = calendar ? calendar->GetDaysPassed() : 0.0f;
            return std::format(R"({{"schema":1,"counter":{},"daysPassed":{:.3f},"note":"S-11 co-save probe"}})", a_counter, days);
        }

        void OnSave(SKSE::SerializationInterface* a_intfc)
        {
            std::string payload;
            {
                const std::scoped_lock l(lock);
                status.payload = MakePayload(status.counter);
                payload = status.payload;
                status.lastEvent = "save";
                ++status.saves;
            }
            if (!a_intfc->OpenRecord(kSpikeRecord, kSpikeVersion)) {
                logger::error("S-11: OpenRecord failed");
                return;
            }
            const auto size = static_cast<std::uint32_t>(payload.size());
            a_intfc->WriteRecordData(size);
            a_intfc->WriteRecordData(payload.data(), size);
            logger::info("S-11: saved {} bytes: {}", size, payload);
        }

        void OnLoad(SKSE::SerializationInterface* a_intfc)
        {
            std::uint32_t type = 0, version = 0, length = 0;
            bool          found = false;
            while (a_intfc->GetNextRecordInfo(type, version, length)) {
                if (type != kSpikeRecord) {
                    logger::warn("S-11: unknown record type {:08X}, skipped", type);
                    continue;
                }
                std::uint32_t size = 0;
                a_intfc->ReadRecordData(size);
                std::string payload(size, '\0');
                a_intfc->ReadRecordData(payload.data(), size);
                int counter = 0;
                if (const auto pos = payload.find("\"counter\":"); pos != std::string::npos) {
                    counter = std::atoi(payload.c_str() + pos + 10);
                }
                const std::scoped_lock l(lock);
                status.payload = payload;
                status.counter = counter;
                found = true;
                logger::info("S-11: loaded record v{} ({} bytes): {}", version, length, payload);
            }
            const std::scoped_lock l(lock);
            status.loadedRecord = found;
            status.lastEvent = "load";
            ++status.loads;
            if (!found) {
                logger::info("S-11: no record in this save (save made before the plugin existed or never saved)");
            }
        }

        void OnRevert(SKSE::SerializationInterface*)
        {
            const std::scoped_lock l(lock);
            status.counter = 0;
            status.payload.clear();
            status.loadedRecord = false;
            status.lastEvent = "revert";
            ++status.reverts;
            logger::info("S-11: revert");
        }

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

    void InstallCoSave()
    {
        auto* intfc = SKSE::GetSerializationInterface();
        intfc->SetUniqueID(kUniqueId);
        intfc->SetSaveCallback(OnSave);
        intfc->SetLoadCallback(OnLoad);
        intfc->SetRevertCallback(OnRevert);
        logger::info("S-11: co-save callbacks installed (id SWBD)");
    }

    void BumpCounter()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            const std::scoped_lock l(lock);
            ++status.counter;
            status.payload = MakePayload(status.counter);
            logger::info("S-11: counter -> {}", status.counter);
        });
    }

    CoSaveStatus GetCoSaveStatus()
    {
        const std::scoped_lock l(lock);
        return status;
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
}
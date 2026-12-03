#include "game/Candidates.h"

#include <unordered_set>

#include "core/Json.h"
#include "core/Paths.h"

namespace SW::Game::Candidates
{
    namespace
    {
        std::shared_ptr<const List> current{ std::make_shared<List>() };
        std::atomic<bool>           queued{ false };
        std::atomic<long long>      lastRequestMs{ 0 };

        std::mutex                            crosshairLock;
        std::optional<Candidate>              lastTarget;
        std::chrono::steady_clock::time_point lastTargetTime;

        long long NowMs()
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        bool IsBasePlugin(std::string_view a_name)
        {
            static constexpr std::string_view kBase[] = { "skyrim.esm", "update.esm", "dawnguard.esm", "hearthfires.esm", "dragonborn.esm", "_resourcepack.esl" };
            std::string lower(a_name);
            std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return std::ranges::find(kBase, lower) != std::end(kBase) || lower.starts_with("cc");
        }

        // ------------------------------------------------------------ English names of base-game NPCs
        // Non-English installs usually overwrite *_english.STRINGS with translated copies, so the names come from
        // names/base_en.json (generated from the vanilla BSA by tools/l10n/build_base_names.py).
        const std::unordered_map<std::string, std::string>& EnglishIndex()
        {
            static const auto index = [] {
                std::unordered_map<std::string, std::string> out;
                if (auto doc = Json::Read(Paths::DataDir() / "names" / "base_en.json"); doc && doc->contains("names")) {
                    for (const auto& [form, name] : (*doc)["names"].items()) {
                        if (name.is_string()) {
                            std::string key = form;
                            std::ranges::transform(key, key.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                            out.emplace(std::move(key), name.get<std::string>());
                        }
                    }
                }
                logger::info("Candidates: {} English base-game names loaded", out.size());
                return out;
            }();
            return index;
        }

        bool InFollowerFaction(RE::TESNPC* a_npc, RE::TESFaction* a_potential, RE::TESFaction* a_current)
        {
            for (const auto& entry : a_npc->factions) {
                if (entry.faction && (entry.faction == a_potential || entry.faction == a_current)) {
                    return true;
                }
            }
            return false;
        }

        std::optional<Candidate> Describe(RE::TESNPC* a_npc, RE::TESFaction* a_potential, RE::TESFaction* a_current)
        {
            if (!a_npc || a_npc->IsPlayer()) {
                return std::nullopt;
            }
            auto* file = a_npc->GetFile(0);
            const char* name = a_npc->GetName();
            if (!file || !name || !*name) {
                return std::nullopt;
            }
            Candidate c;
            c.plugin = file->GetFilename();
            c.localId = a_npc->GetLocalFormID();
            c.form = std::format("{}|0x{:06X}", c.plugin, c.localId);
            c.name = name;
            c.englishName = EnglishNameOf(c.form);
            c.race = a_npc->race && a_npc->race->GetName() ? a_npc->race->GetName() : "";
            c.female = a_npc->IsFemale();
            c.unique = a_npc->IsUnique();
            c.follower = InFollowerFaction(a_npc, a_potential, a_current);
            c.modDefined = !IsBasePlugin(c.plugin);
            return c;
        }

        class CrosshairSink final : public RE::BSTEventSink<SKSE::CrosshairRefEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const SKSE::CrosshairRefEvent* a_event, RE::BSTEventSource<SKSE::CrosshairRefEvent>*) override
            {
                if (!a_event || !a_event->crosshairRef) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                auto* actor = a_event->crosshairRef->As<RE::Actor>();
                auto* npc = actor ? actor->GetActorBase() : nullptr;
                if (npc) {
                    auto* potential = RE::TESForm::LookupByID<RE::TESFaction>(0x0005C84D);
                    auto* currentF = RE::TESForm::LookupByID<RE::TESFaction>(0x0005C84E);
                    if (auto c = Describe(npc, potential, currentF)) {
                        c->nearby = true;
                        const std::scoped_lock l(crosshairLock);
                        lastTarget = std::move(c);
                        lastTargetTime = std::chrono::steady_clock::now();
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void Scan()
        {
            auto  list = std::make_shared<List>();
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) {
                return;
            }
            // PotentialFollowerFaction / CurrentFollowerFaction (Skyrim.esm)
            auto* potential = RE::TESForm::LookupByID<RE::TESFaction>(0x0005C84D);
            auto* currentF = RE::TESForm::LookupByID<RE::TESFaction>(0x0005C84E);

            std::unordered_set<const RE::TESNPC*> loaded;
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                lists->ForEachHighActor([&](RE::Actor* a) {
                    if (a) {
                        loaded.insert(a->GetActorBase());
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            for (auto* npc : data->GetFormArray<RE::TESNPC>()) {
                if (!npc || !npc->IsUnique() || !npc->race || !npc->race->GetPlayable()) {
                    continue;
                }
                auto c = Describe(npc, potential, currentF);
                if (!c) {
                    continue;
                }
                c->nearby = loaded.contains(npc);
                list->items.push_back(std::move(*c));
            }
            std::ranges::sort(list->items, [](const Candidate& a, const Candidate& b) {
                if (a.nearby != b.nearby) return a.nearby;
                if (a.follower != b.follower) return a.follower;
                if (a.plugin != b.plugin) return a.plugin < b.plugin;
                return a.name < b.name;
            });
            list->scannedAtMs = NowMs();
            logger::info("Candidates: {} unique named NPCs ({} in follower factions, {} from mods)", list->items.size(),
                std::ranges::count_if(list->items, [](const Candidate& c) { return c.follower; }),
                std::ranges::count_if(list->items, [](const Candidate& c) { return c.modDefined; }));
            std::atomic_store(&current, std::shared_ptr<const List>(std::move(list)));
        }
    }

    void RequestScan()
    {
        const auto now = NowMs();
        if (queued.load() || now - lastRequestMs.load() < 2000) {
            return;
        }
        lastRequestMs = now;
        queued = true;
        SKSE::GetTaskInterface()->AddTask([]() {
            Scan();
            queued = false;
        });
    }

    std::shared_ptr<const List> Get() { return std::atomic_load(&current); }

    std::string EnglishNameOf(const std::string& a_form)
    {
        std::string key = a_form;
        std::ranges::transform(key, key.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        const auto& index = EnglishIndex();
        const auto  it = index.find(key);
        return it == index.end() ? std::string{} : it->second;
    }

    void InstallCrosshair()
    {
        static CrosshairSink sink;
        if (auto* source = SKSE::GetCrosshairRefEventSource()) {
            source->AddEventSink(&sink);
        }
    }

    std::optional<Candidate> LastTargeted(float* a_secondsAgo)
    {
        const std::scoped_lock l(crosshairLock);
        if (a_secondsAgo && lastTarget) {
            *a_secondsAgo = std::chrono::duration<float>(std::chrono::steady_clock::now() - lastTargetTime).count();
        }
        return lastTarget;
    }
}
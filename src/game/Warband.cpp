#include "game/Warband.h"

#include "core/Json.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "data/Loader.h"
#include "domain/Names.h"
#include "game/BaseFormFactions.h"
#include "game/FormLookup.h"

namespace SW::Game
{
    namespace
    {
        long long NowMs()
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        std::string_view SeverityName(Domain::Severity a_severity)
        {
            switch (a_severity) {
            case Domain::Severity::Info:
                return "info";
            case Domain::Severity::Warning:
                return "warning";
            default:
                return "error";
            }
        }

        bool FileExists(const std::filesystem::path& a_path)
        {
            std::error_code ec;
            return std::filesystem::exists(a_path, ec);
        }

        bool SmfChineseEnabled()
        {
            std::ifstream file(std::filesystem::path("Data") / "SKSE" / "Plugins" / "SKSEMenuFramework.ini");
            std::string   line;
            while (std::getline(file, line)) {
                if (line.find("EnableChinese") != std::string::npos) {
                    return line.find("true") != std::string::npos || line.find('1') != std::string::npos;
                }
            }
            return false;
        }
    }

    Warband& Warband::Get()
    {
        static Warband instance;
        return instance;
    }

    void Warband::Load()
    {
        Domain::ValidationReport report;
        auto                     roster = Data::LoadPreset(Paths::DataDir(), "default", report);
        logger::info("Preset 'default': {} members, {} units, {} posts, {} assignments, {} rank grants, {} ranks",
            roster.members.size(), roster.units.size(), roster.posts.size(), roster.assignments.size(), roster.grants.size(), roster.ladder.size());
        for (const auto& issue : report.issues) {
            logger::info("  [{}] {} {}: {}", SeverityName(issue.severity), issue.code, issue.where, issue.message);
        }
        std::atomic_store(&_model, std::shared_ptr<const Model>(std::make_shared<Model>(std::move(roster), std::move(report))));
    }

    void Warband::OnDataLoaded()
    {
        const auto model = GetModel();
        _staticHealth.clear();
        _npcs.clear();
        _factions.clear();

        // ---------------------------------------------------------------- plugin + factions (esp_forms.json)
        std::string plugin = "SkyrimWarband.esp";
        if (auto forms = Json::Read(Paths::DataDir() / "esp_forms.json"); forms && forms->contains("forms")) {
            plugin = forms->value("plugin", plugin);
            if (IsPluginLoaded(plugin)) {
                for (const auto& [edid, idText] : (*forms)["forms"].items()) {
                    if (edid.rfind("SW_", 0) != 0 || !idText.is_string()) {
                        continue;
                    }
                    const auto ref = Domain::FormRef::Parse(plugin + "|" + idText.get<std::string>());
                    LookupError error{};
                    if (auto* faction = ref ? Lookup<RE::TESFaction>(*ref, error) : nullptr) {
                        _factions[edid] = faction;
                    }
                }
            }
        }
        if (!IsPluginLoaded(plugin)) {
            _staticHealth.push_back({ HealthLevel::Error, "health.espMissing", plugin });
            logger::error("{} is not loaded: faction sync and dialogue are disabled", plugin);
        } else {
            logger::info("{}: {} warband factions resolved", plugin, _factions.size());
        }

        // ---------------------------------------------------------------- members
        int missing = 0;
        for (const auto& member : model->roster.members) {
            std::vector<RE::TESNPC*> npcs;
            for (const auto& ref : member.forms) {
                LookupError error{};
                if (auto* npc = Lookup<RE::TESNPC>(ref, error)) {
                    npcs.push_back(npc);
                } else {
                    logger::info("Member {}: {} ({})", member.id, ref.ToString(), ToString(error));
                }
            }
            if (!member.forms.empty() && npcs.empty()) {
                ++missing;
            }
            _npcs[member.id] = std::move(npcs);
        }
        if (missing > 0) {
            _staticHealth.push_back({ HealthLevel::Info, "health.membersMissing", std::to_string(missing) });
        }

        // ---------------------------------------------------------------- other checks
        const auto& report = model->report;
        if (const int errors = report.Count(Domain::Severity::Error); errors > 0) {
            _staticHealth.push_back({ HealthLevel::Error, "health.configErrors", std::to_string(errors) });
        } else if (const int warnings = report.Count(Domain::Severity::Warning); warnings > 0) {
            _staticHealth.push_back({ HealthLevel::Warning, "health.configWarnings", std::to_string(warnings) });
        }
        if (!FileExists(std::filesystem::path("Data") / "SKSE" / "Plugins" / "Fuz Ro D'oh.dll")) {
            _staticHealth.push_back({ HealthLevel::Warning, "health.fuzMissing", {} });
        }
        if (Settings::Get().language != "en" && !SmfChineseEnabled()) {
            // checked again by the UI against the active language; recorded here for the log
            logger::info("SKSEMenuFramework.ini: EnableChinese is off");
        }

        InjectFactions("data loaded");
        Refresh();
    }

    void Warband::OnGameLoaded()
    {
        InjectFactions("game loaded");
        Refresh();
    }

    void Warband::InjectFactions(std::string_view a_phase)
    {
        const auto model = GetModel();
        if (!model || _factions.empty()) {
            return;
        }
        const auto find = [&](const std::string& a_edid) -> RE::TESFaction* {
            const auto it = _factions.find(a_edid);
            return it == _factions.end() ? nullptr : it->second;
        };
        auto* warband = find("SW_Warband");
        auto* rank = find("SW_Rank");
        auto* grade = find("SW_PostGrade");

        int injected = 0;
        for (const auto& member : model->roster.members) {
            const auto it = _npcs.find(member.id);
            if (it == _npcs.end() || it->second.empty()) {
                continue;
            }
            const bool active = member.status == Domain::MemberStatus::Active;
            const auto level = model->ranks.LevelOf(member.id);
            const auto postGrade = static_cast<std::int8_t>(model->posts.GradeOf(member.id));
            auto*      identity = member.identityFaction.empty() ? nullptr : find(member.identityFaction);

            for (auto* npc : it->second) {
                // identical result on every pass; removal keeps config changes from leaving stale entries
                for (auto* faction : { warband, rank, grade, identity }) {
                    if (faction) {
                        BaseFormFactions::Remove(npc, faction);
                    }
                }
                if (!active) {
                    continue;
                }
                if (warband) {
                    BaseFormFactions::Inject(npc, warband, 0);
                }
                if (rank && level) {
                    BaseFormFactions::Inject(npc, rank, static_cast<std::int8_t>(*level - 1));
                }
                if (grade) {
                    BaseFormFactions::Inject(npc, grade, postGrade);
                }
                if (identity) {
                    BaseFormFactions::Inject(npc, identity, 0);
                }
                ++injected;
            }
        }
        logger::info("Faction sync ({}): {} NPC base forms updated", a_phase, injected);
    }

    void Warband::RequestRefresh()
    {
        const auto now = NowMs();
        if (now - _lastRefreshMs.load() < 500 || _refreshQueued.exchange(true)) {
            return;
        }
        _lastRefreshMs = now;
        SKSE::GetTaskInterface()->AddTask([this]() {
            Refresh();
            _refreshQueued = false;
        });
    }

    void Warband::Refresh()
    {
        auto snapshot = std::make_shared<RuntimeSnapshot>();
        snapshot->health = _staticHealth;

        auto* player = RE::PlayerCharacter::GetSingleton();
        snapshot->inGame = player && player->GetParentCell();

        // loaded actors by base form
        std::unordered_map<const RE::TESNPC*, RE::Actor*> loaded;
        if (snapshot->inGame) {
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                lists->ForEachHighActor([&](RE::Actor* a_actor) {
                    if (a_actor) {
                        loaded.try_emplace(a_actor->GetActorBase(), a_actor);
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
        }

        if (const auto model = GetModel()) {
            for (const auto& member : model->roster.members) {
                MemberRuntime runtime;
                const auto    it = _npcs.find(member.id);
                if (it != _npcs.end() && !it->second.empty()) {
                    runtime.installed = true;
                    runtime.presence = Presence::Unloaded;
                    runtime.formText = std::format("{}|0x{:06X}", it->second.front()->GetFile(0) ? it->second.front()->GetFile(0)->GetFilename() : "?"sv,
                        it->second.front()->GetLocalFormID());
                    for (auto* npc : it->second) {
                        const auto actorIt = loaded.find(npc);
                        if (actorIt == loaded.end()) {
                            continue;
                        }
                        auto* actor = actorIt->second;
                        runtime.presence = actor->IsDead() ? Presence::Dead : actor->IsPlayerTeammate() ? Presence::Following : Presence::Nearby;
                        if (auto* location = actor->GetCurrentLocation()) {
                            runtime.location = location->GetName();
                        }
                        break;
                    }
                }
                snapshot->members.emplace(member.id, std::move(runtime));
            }
        }
        std::atomic_store(&_runtime, std::shared_ptr<const RuntimeSnapshot>(std::move(snapshot)));
    }
}

#include "game/Warband.h"

#include "core/Json.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "data/Loader.h"
#include "data/PlanImport.h"
#include "data/StateCodec.h"
#include "domain/Names.h"
#include "domain/Stations.h"
#include "game/BaseFormFactions.h"
#include "game/FormLookup.h"
#include "game/StationSync.h"
#include "game/Text.h"
#include "l10n/Localization.h"

namespace SW::Game
{
    namespace
    {
        // How strongly an actor looks like she is following the player right now (loaded actors only).
        //   Strong: player teammate flag; vanilla current-follower faction; a follow / escort / accompany package.
        //   Weak:   idling (sandbox) close to the player - followers with their own system wait like this.
        // The procedure type is read from the package, so templated follower packages of any framework are
        // recognised without knowing their ids (Sofia's FollowPlayer template is packType 18 but procedure Follow).
        enum class FollowSignal { None, Weak, Strong };

        FollowSignal ClassifyFollow(RE::Actor* a_actor)
        {
            if (!a_actor || a_actor->IsDead() || !a_actor->Is3DLoaded()) {
                return FollowSignal::None;
            }
            if (a_actor->IsPlayerTeammate()) {
                return FollowSignal::Strong;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return FollowSignal::None;
            }
            const float distance = a_actor->GetPosition().GetDistance(player->GetPosition());
            if (distance > 4000.0f) {
                return FollowSignal::None;
            }
            if (auto* current = RE::TESForm::LookupByID<RE::TESFaction>(0x0005C84E); current && a_actor->IsInFaction(current)) {
                return FollowSignal::Strong;
            }
            const auto* pack = a_actor->GetCurrentPackage();
            if (!pack) {
                return FollowSignal::None;
            }
            if (const char* edid = pack->GetFormEditorID(); edid && std::string_view(edid).starts_with("SW_Station")) {
                return FollowSignal::None;   // our own package says nothing about following
            }
            using PT = RE::PACKAGE_PROCEDURE_TYPE;
            const auto procedure = pack->procedureType.get();
            if (procedure == PT::kFollowWithEscort || procedure == PT::kFollowWithoutEscort || procedure == PT::kAccompany || procedure == PT::kAmbushFollow ||
                procedure == PT::kEscortActor) {
                return FollowSignal::Strong;
            }
            const auto type = pack->packData.packType.get();
            if (type == RE::PACKAGE_TYPE::kFollow || type == RE::PACKAGE_TYPE::kEscort) {
                return FollowSignal::Strong;
            }
            if (procedure == PT::kSandbox && distance < 1500.0f) {
                return FollowSignal::Weak;
            }
            return FollowSignal::None;
        }

        bool FollowsPlayer(RE::Actor* a_actor) { return ClassifyFollow(a_actor) == FollowSignal::Strong; }
    }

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

    namespace
    {
        constexpr std::uint32_t kCoSaveId = 'SWBD';
        constexpr std::uint32_t kStateRecord = 'STAT';
        constexpr std::uint32_t kStateRecordVersion = 1;

        void SaveThunk(SKSE::SerializationInterface* a_intfc) { Warband::Get().OnSave(a_intfc); }
        void LoadThunk(SKSE::SerializationInterface* a_intfc) { Warband::Get().OnLoad(a_intfc); }
        void RevertThunk(SKSE::SerializationInterface*) { Warband::Get().OnRevert(); }

        void LogReport(const Domain::ValidationReport& a_report)
        {
            for (const auto& issue : a_report.issues) {
                logger::info("  [{}] {} {}: {}", SeverityName(issue.severity), issue.code, issue.where, issue.message);
            }
        }
    }

    void Warband::Load()
    {
        Domain::ValidationReport report;
        _preset = Data::LoadPreset(Paths::DataDir(), "default", report);
        if (auto manifest = Json::Read(Paths::DataDir() / "presets" / "default" / "manifest.json")) {
            _presetVersion = manifest->value("version", "");
        }
        logger::info("Preset 'default' {}: {} members, {} units, {} posts, {} assignments, {} rank grants, {} ranks", _presetVersion,
            _preset.members.size(), _preset.units.size(), _preset.posts.size(), _preset.assignments.size(), _preset.grants.size(), _preset.ladder.size());
        LogReport(report);
        {
            Domain::ValidationReport legacyReport;
            _legacy = Data::LoadLegacyMembers(Paths::DataDir() / "presets" / "legacy-0.2" / "members.json", legacyReport);
            logger::info("Legacy v0.2 members (save migration): {}", _legacy.size());
            LogReport(legacyReport);
        }
        // Until a save is loaded the panel shows the preset itself.
        auto model = std::make_shared<Model>(_preset, std::move(report));
        model->preset = _preset;
        std::atomic_store(&_model, std::shared_ptr<const Model>(std::move(model)));
    }

    Domain::GameDate Warband::Today() const
    {
        Domain::GameDate d;
        if (auto* calendar = RE::Calendar::GetSingleton()) {
            d.days = calendar->GetDaysPassed();
            d.year = static_cast<int>(calendar->GetYear());
            d.month = static_cast<int>(calendar->GetMonth());
            d.day = static_cast<int>(calendar->GetDay());
        }
        return d;
    }

    void Warband::Publish(Domain::WarbandState a_state, bool a_hasState)
    {
        Domain::ValidationReport report;
        auto roster = a_hasState ? Domain::Compose(_preset, a_state, report) : _preset;
        if (report.Count(Domain::Severity::Error) > 0) {
            logger::warn("State composed with {} error(s):", report.Count(Domain::Severity::Error));
            LogReport(report);
        }
        auto model = std::make_shared<Model>(std::move(roster), std::move(report), std::move(a_state), a_hasState);
        model->preset = _preset;
        std::atomic_store(&_model, std::shared_ptr<const Model>(std::move(model)));
    }

    void Warband::Submit(Domain::Command a_command)
    {
        SKSE::GetTaskInterface()->AddTask([this, command = std::move(a_command)]() { (void)ExecuteCommand(command); });
    }

    bool Warband::ExecuteCommand(const Domain::Command& a_command)
    {
        if (_needsInit) {
            logger::warn("Command ignored: no save loaded");
            return false;
        }
        // v0.25: stations of every member before the order, to find out whose station it changes
        const auto stationsOf = [this]() {
            std::unordered_map<std::string, std::uint32_t> map;
            if (const auto m = GetModel()) {
                for (const auto& member : m->roster.members) {
                    if (member.status != Domain::MemberStatus::Active || member.isPlayer) {
                        continue;
                    }
                    const auto resolved = Domain::ResolveStation(m->roster, _state, member.id);
                    const auto* station = resolved ? Domain::FindStation(_state, resolved->station) : nullptr;
                    map[member.id] = station ? station->markerFormId : 0;
                }
            }
            return map;
        };
        const auto stationsBefore = stationsOf();
        // v0.25: the marker of a removed station is deleted after the order is issued
        std::uint32_t removedMarker = 0;
        if (const auto* remove = std::get_if<Domain::RemoveStationCmd>(&a_command)) {
            if (const auto* station = Domain::FindStation(_state, remove->station)) {
                removedMarker = station->markerFormId;
            }
        }
        const auto result = Domain::Execute(_state, _preset, a_command, Today());
        Publish(_state, true);
        const auto model = GetModel();
        if (!result.Ok()) {
            std::string reason;
            for (const auto& issue : result.issues) {
                if (issue.severity == Domain::Severity::Error) {
                    reason = Text::IssueText(*model, issue);
                    break;
                }
            }
            logger::warn("Command rejected: {}", reason);
            RE::SendHUDMessage::ShowHUDMessage(L10n::Format("notify.rejected", { { "reason", reason } }).c_str(), nullptr, false);
            return false;
        }
        const auto text = std::format("{}: {}", Text::OrderNumber(result.orderNumber), Text::OrderText(*model, result.kind, result.args));
        logger::info("Order No. {} issued ({})", result.orderNumber, Domain::Names::ToName(result.kind));
        InjectFactions("order");
        if (removedMarker) {
            StationSync::DeleteMarker(removedMarker);
        }
        if (std::holds_alternative<Domain::RemoveStationCmd>(a_command) || std::holds_alternative<Domain::MoveStationCmd>(a_command)) {
            CheckStationMarkers();
        }
        std::unordered_set<std::string> changed;
        for (const auto& [id, marker] : stationsOf()) {
            const auto before = stationsBefore.find(id);
            if (marker != 0 && (before == stationsBefore.end() || before->second != marker)) {
                changed.insert(id);
            }
        }
        SyncStations(&changed);   // posts, units and stations all change where members live
        Refresh();
        RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, false);
        return true;
    }

    // ---------------------------------------------------------------- v0.25 stations
    namespace
    {
        Domain::StationPlace ToPlace(const StationSync::MarkerInfo& a_info)
        {
            return { a_info.formId, a_info.location, a_info.cell, a_info.x, a_info.y, a_info.z };
        }

        std::string PlayerLocationName()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (auto* location = player ? player->GetCurrentLocation() : nullptr; location && location->GetName() && *location->GetName()) {
                return location->GetName();
            }
            if (auto* cell = player ? player->GetParentCell() : nullptr; cell && cell->GetName() && *cell->GetName()) {
                return cell->GetName();
            }
            return {};
        }
    }

    void Warband::CreateStationHere(std::string a_name)
    {
        SKSE::GetTaskInterface()->AddTask([this, name = std::move(a_name)]() {
            if (_needsInit) {
                return;
            }
            Domain::CreateStationCmd cmd{ name.empty() ? PlayerLocationName() : name, {} };
            if (!Domain::Check(_state, _preset, cmd, Today()).Ok()) {
                (void)ExecuteCommand(cmd);   // reports the reason, places nothing
                return;
            }
            const auto info = StationSync::CreateMarkerAtPlayer();
            if (!info) {
                RE::SendHUDMessage::ShowHUDMessage(L10n::T("notify.stationMarkerFailed"), nullptr, false);
                return;
            }
            cmd.place = ToPlace(*info);
            if (!ExecuteCommand(cmd)) {
                StationSync::DeleteMarker(info->formId);
            }
        });
    }

    void Warband::MoveStationHere(std::string a_station)
    {
        SKSE::GetTaskInterface()->AddTask([this, id = std::move(a_station)]() {
            if (_needsInit) {
                return;
            }
            Domain::MoveStationCmd cmd{ id, {} };
            const auto* station = Domain::FindStation(_state, id);
            if (!station || !Domain::Check(_state, _preset, cmd, Today()).Ok()) {
                (void)ExecuteCommand(cmd);
                return;
            }
            StationSync::MarkerInfo info;
            if (!StationSync::MoveMarkerToPlayer(station->markerFormId, &info)) {
                // the marker is lost (R23): place a new one, the order records its form id
                const auto created = StationSync::CreateMarkerAtPlayer();
                if (!created) {
                    RE::SendHUDMessage::ShowHUDMessage(L10n::T("notify.stationMarkerFailed"), nullptr, false);
                    return;
                }
                logger::info("Station {}: marker {:08X} was lost, replaced by {:08X}", id, station->markerFormId, created->formId);
                info = *created;
            }
            cmd.place = ToPlace(info);
            (void)ExecuteCommand(cmd);
        });
    }

    void Warband::GoToStation(std::string a_station)
    {
        SKSE::GetTaskInterface()->AddTask([this, id = std::move(a_station)]() {
            if (const auto* station = Domain::FindStation(_state, id)) {
                StationSync::MovePlayerTo(station->markerFormId);
            }
        });
    }

    void Warband::CheckStationMarkers()
    {
        std::erase_if(_stateHealth, [](const HealthItem& a) { return a.key == "health.stationLost"; });
        for (const auto& station : _state.stations) {
            if (!StationSync::Describe(station.markerFormId)) {
                logger::warn("Station {} ({}): marker {:08X} not found", station.id, station.name, station.markerFormId);
                _stateHealth.push_back({ HealthLevel::Warning, "health.stationLost", station.name });
            }
        }
    }

    void Warband::SyncStations(const std::unordered_set<std::string>* a_moveNow)
    {
        if (_needsInit) {
            return;
        }
        if (_state.stations.empty() && _state.parkingMarker == 0) {
            return;   // stations never used in this save: leave the quest alone (no parking marker either)
        }
        const auto model = GetModel();
        if (!model) {
            return;
        }
        std::vector<StationSync::Posting> postings;
        int                               notPlaced = 0;
        for (const auto& member : model->roster.members) {
            if (member.status != Domain::MemberStatus::Active || member.isPlayer) {
                continue;
            }
            if (_latched.contains(member.id) || IsExempt(member.id)) {
                continue;   // follows the player (or belongs to her own mod): her AI is not ours to set
            }
            const auto resolved = Domain::ResolveStation(model->roster, _state, member.id);
            const auto* station = resolved ? Domain::FindStation(_state, resolved->station) : nullptr;
            if (!station || !station->markerFormId) {
                continue;
            }
            const auto& npcs = NpcsOf(member);
            auto*       actor = npcs.empty() ? nullptr : StationSync::ActorOf(npcs);
            if (!actor) {
                ++notPlaced;   // not installed or no persistent actor
                continue;
            }
            if (actor->IsDead()) {
                continue;
            }
            postings.push_back({ member.id, actor, station->markerFormId });
        }
        const auto result = StationSync::Apply(postings);
        if (a_moveNow && !a_moveNow->empty() && Settings::Get().moveDistantMembers) {
            // Offscreen NPCs rarely path between interiors by themselves: place members whose station changed.
            int moved = 0;
            for (const auto& p : postings) {
                if (!a_moveNow->contains(p.member) || !p.actor) {
                    continue;
                }
                auto* marker = RE::TESForm::LookupByID<RE::TESObjectREFR>(p.marker);
                if (!marker || p.actor->IsDead() || p.actor->IsInCombat() || p.actor->IsPlayerTeammate() || FollowsPlayer(p.actor)) {
                    continue;
                }
                const bool sameCell = p.actor->GetParentCell() && p.actor->GetParentCell() == marker->GetParentCell();
                if (p.actor->Is3DLoaded() || sameCell) {
                    continue;   // visible or already there: the sandbox AI walks her over
                }
                p.actor->MoveTo(marker);
                ++moved;
                logger::info("Stations: {} moved to her new station", p.member);
            }
            if (moved > 0) {
                for (const auto& p : postings) {
                    if (p.actor) {
                        p.actor->EvaluatePackage(true, false);
                    }
                }
            }
        }
        _state.parkingMarker = StationSync::ParkingMarker();
        for (const auto& id : result.skipped) {
            logger::info("Stations: {} not posted (no actor, lost marker or no free slot)", id);
        }
        std::erase_if(_stateHealth, [](const HealthItem& a) { return a.key == "health.stationSlotsFull"; });
        if (static_cast<int>(postings.size()) > StationSync::SlotCount()) {
            _stateHealth.push_back({ HealthLevel::Warning, "health.stationSlotsFull", std::to_string(postings.size() - StationSync::SlotCount()) });
        }
        logger::info("Stations: {} member(s) posted, {} without actor", result.filled, notPlaced);
    }

    void Warband::InstallCoSave()
    {
        auto* intfc = SKSE::GetSerializationInterface();
        intfc->SetUniqueID(kCoSaveId);
        intfc->SetSaveCallback(SaveThunk);
        intfc->SetLoadCallback(LoadThunk);
        intfc->SetRevertCallback(RevertThunk);
        logger::info("Co-save callbacks installed (id SWBD)");
    }

    void Warband::OnRevert()
    {
        _state = {};
        _stateLoaded = false;
        _needsInit = true;
        _stateHealth.clear();
        _migrationOrder = 0;
        _autoEnlisted.clear();
    }

    void Warband::OnSave(SKSE::SerializationInterface* a_intfc)
    {
        if (_needsInit) {
            logger::warn("Save requested before the warband state was initialised; nothing written");
            return;
        }
        const auto text = Data::Encode(_state);
        const auto size = static_cast<std::uint32_t>(text.size());
        if (!a_intfc->OpenRecord(kStateRecord, kStateRecordVersion) || !a_intfc->WriteRecordData(size) || !a_intfc->WriteRecordData(text.data(), size)) {
            logger::error("Co-save: writing the state record failed");
            return;
        }
        logger::info("Co-save: saved state ({} bytes, {} orders)", size, _state.orders.size());
    }

    void Warband::OnLoad(SKSE::SerializationInterface* a_intfc)
    {
        std::uint32_t type = 0, version = 0, length = 0;
        while (a_intfc->GetNextRecordInfo(type, version, length)) {
            if (type != kStateRecord) {
                logger::info("Co-save: skipping record {:08X} v{} ({} bytes)", type, version, length);  // e.g. old spike records
                continue;
            }
            std::uint32_t size = 0;
            if (a_intfc->ReadRecordData(size) != sizeof(size) || size > length) {
                logger::error("Co-save: state record header is damaged");
                continue;
            }
            std::string text(size, char{ 0 });
            a_intfc->ReadRecordData(text.data(), size);

            Domain::WarbandState     state;
            Domain::ValidationReport report;
            const auto               result = Data::Decode(text, state, report, { &_preset, &_legacy });
            LogReport(report);
            if (result == Data::DecodeResult::Ok) {
                if (report.Has("C07") && !state.orders.empty() && state.orders.back().kind == Domain::OrderKind::Restructure) {
                    _migrationOrder = state.orders.back().number;   // dated in OnGameLoaded
                    _stateHealth.push_back({ HealthLevel::Info, "health.structureMigrated", std::to_string(_migrationOrder) });
                }
                _state = std::move(state);
                _stateLoaded = true;
                _needsInit = false;
                logger::info("Co-save: loaded state (preset {} {}, {} members, {} orders)", _state.presetId, _state.presetVersion, _state.members.size(), _state.orders.size());
            } else {
                // keep the raw text so nothing is lost, then fall back to the preset
                if (auto dir = Paths::UserDir()) {
                    const auto file = *dir / "recovery" / std::format("state-{}.json", std::chrono::system_clock::now().time_since_epoch().count());
                    std::filesystem::create_directories(file.parent_path());
                    std::ofstream(file, std::ios::binary) << text;
                    logger::error("Co-save: state could not be read ({}); raw data kept in {}", Data::ToString(result), file.string());
                }
                _stateHealth.push_back({ HealthLevel::Error, "health.stateUnreadable", std::string(Data::ToString(result)) });
                _pendingNotice = "notify.stateUnreadable";
            }
        }
    }

    void Warband::MergePresetMembers()
    {
        const int added = Domain::MergeNewMembers(_state, _preset, Today());
        logger::info("Merged {} new preset member(s)", added);
        std::erase_if(_stateHealth, [](const HealthItem& a) { return a.key == "health.presetNewMembers"; });
        InjectFactions("merge");
        Publish(_state, true);
        Refresh();
    }

    bool Warband::ExportState() const
    {
        const auto dir = Paths::UserDir();
        if (!dir) {
            return false;
        }
        const auto file = *dir / "exports" / std::format("warband-{}.json", std::chrono::system_clock::now().time_since_epoch().count() / 10000000);
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << Data::Encode(_state);
        logger::info("Exported state to {}", file.string());
        return true;
    }

    void Warband::OnDataLoaded()
    {
        const auto model = GetModel();
        _staticHealth.clear();
        _npcs.clear();
        _factions.clear();
        _helloChance = nullptr;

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
                    auto*       form = ref ? LookupForm(*ref, error) : nullptr;
                    if (auto* faction = form ? form->As<RE::TESFaction>() : nullptr) {
                        _factions[edid] = faction;
                    } else if (auto* global = form && edid == "SW_HelloChance" ? form->As<RE::TESGlobal>() : nullptr) {
                        _helloChance = global;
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
        if (const auto& l10n = L10n::CurrentCompleteness(); !l10n.isBase) {
            // L10N-07: the active translation lacks interface strings or was made for an older version
            if (l10n.MissingUi() > 0) {
                _staticHealth.push_back({ HealthLevel::Warning, "health.translationIncomplete", std::to_string(l10n.MissingUi()) });
            }
            if (l10n.outdated) {
                _staticHealth.push_back({ HealthLevel::Warning, "health.translationOutdated", l10n.targetVersion.empty() ? "?"s : l10n.targetVersion });
            }
        }
        if (Settings::Get().language != "en" && !SmfChineseEnabled()) {
            // checked again by the UI against the active language; recorded here for the log
            logger::info("SKSEMenuFramework.ini: EnableChinese is off");
        }

        InjectFactions("data loaded");
        ApplyHelloChance();
        Refresh();
        StartRecruitWatch();
    }

    void Warband::StartRecruitWatch()
    {
        if (_recruitWatch.exchange(true)) {
            return;
        }
        std::thread([this]() {
            int tick = 0;
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1500));
                SKSE::GetTaskInterface()->AddTask([this]() { GuardStations(); });
                if (++tick % 2 == 0 && Settings::Get().recruitOnFollow) {
                    SKSE::GetTaskInterface()->AddTask([this]() { CheckRecruits(); });
                }
            }
        }).detach();
        logger::info("Recruit-on-follow watch started (setting: {})", Settings::Get().recruitOnFollow);
    }

    void Warband::OnStationExemptChanged()
    {
        SyncStations();
        Refresh();
    }

    bool Warband::IsExempt(const std::string& a_member) const
    {
        const auto& list = Settings::Get().stationExempt;
        return std::ranges::find(list, a_member) != list.end();
    }

    // Engine conditions alone cannot tell "following" from "waiting" for followers with their own system
    // (Sofia toggles the teammate flag and uses her own follow packages), so the station AI cannot simply be
    // switched by GetPlayerTeammate. Instead: a member seen following is released from her slot (latched); only her
    // own AI runs. She is posted again after several polls (about 8 s) without any follow signal, or at once when
    // she is far from the player or not loaded.
    void Warband::GuardStations()
    {
        if (_needsInit || (_state.stations.empty() && _state.parkingMarker == 0)) {
            return;
        }
        const auto model = GetModel();
        auto*      player = RE::PlayerCharacter::GetSingleton();
        if (!model || !model->hasState || !player || !player->GetParentCell()) {
            return;
        }
        bool changed = false;
        for (const auto& member : model->roster.members) {
            if (member.status != Domain::MemberStatus::Active || member.isPlayer || IsExempt(member.id)) {
                continue;
            }
            const auto& npcs = NpcsOf(member);
            auto*       actor = npcs.empty() ? nullptr : StationSync::ActorOf(npcs);
            if (!actor) {
                continue;
            }
            const auto signal = ClassifyFollow(actor);
            const bool latched = _latched.contains(member.id);
            if (!latched) {
                if (signal == FollowSignal::Strong) {
                    _latched.insert(member.id);
                    _calm[member.id] = 0;
                    changed = true;
                    logger::info("Duty: {} is following the player: released from her station", member.id);
                }
                continue;
            }
            if (signal == FollowSignal::Strong || signal == FollowSignal::Weak) {
                _calm[member.id] = 0;   // still with the player (waiting beside her counts)
                continue;
            }
            // no signal: far away, not loaded, or dismissed and idle elsewhere
            if (++_calm[member.id] >= 5 || !actor->Is3DLoaded()) {
                _latched.erase(member.id);
                _calm.erase(member.id);
                changed = true;
                logger::info("Duty: {} no longer follows the player: back to her station", member.id);
            }
        }
        if (changed) {
            SyncStations();
            Refresh();
        }
    }

    void Warband::CheckRecruits()
    {
        if (_needsInit || !Settings::Get().recruitOnFollow) {
            return;
        }
        const auto model = GetModel();
        auto*      player = RE::PlayerCharacter::GetSingleton();
        if (!model || !model->hasState || !player || !player->GetParentCell()) {
            return;
        }
        std::vector<const Domain::Member*> planned;
        for (const auto& m : model->roster.members) {
            if (m.status == Domain::MemberStatus::NotJoined && !m.plannedPost.empty() && !m.forms.empty() && !_autoEnlisted.contains(m.id)) {
                planned.push_back(&m);
            }
        }
        if (planned.empty()) {
            return;
        }
        // bases (and template chain) of every loaded teammate
        std::unordered_set<const RE::TESNPC*> teammates;
        if (auto* lists = RE::ProcessLists::GetSingleton()) {
            lists->ForEachHighActor([&](RE::Actor* a_actor) {
                if (!a_actor || a_actor->IsDead() || !a_actor->IsPlayerTeammate()) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                auto add = [&](const RE::TESForm* a_form) {
                    if (const auto* npc = a_form ? a_form->As<RE::TESNPC>() : nullptr) {
                        teammates.insert(npc);
                    }
                };
                auto* base = a_actor->GetActorBase();
                add(base);
                add(a_actor->GetBaseObject());
                if (base) {
                    add(base->faceNPC);
                    add(base->GetRootFaceNPC());
                    const RE::TESForm* t = base->baseTemplateForm;
                    for (int depth = 0; t && depth < 8; ++depth) {
                        add(t);
                        const auto* npc = t->As<RE::TESNPC>();
                        t = npc ? npc->baseTemplateForm : nullptr;
                    }
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
        }
        if (teammates.empty()) {
            return;
        }
        for (const auto* member : planned) {
            const auto& npcs = NpcsOf(*member);
            if (std::ranges::any_of(npcs, [&](RE::TESNPC* a_npc) { return teammates.contains(a_npc); })) {
                _autoEnlisted.insert(member->id);
                logger::info("Recruit on follow: {} follows the Commander - enlisting", member->id);
                Submit(Domain::EnlistCmd{ member->id });
            }
        }
    }

    void Warband::OnGameLoaded()
    {
        if (_needsInit) {
            const auto today = Today();
            _state = Domain::InitialState(_preset, today, "default", _presetVersion);
            _needsInit = false;
            _stateHealth.push_back({ HealthLevel::Info, "health.stateInitialised", {} });
            _pendingNotice = "notify.initialised";
            logger::info("No warband data in this save: initialised from the preset (Order No. 1, day {:.1f})", today.days);
        } else if (_migrationOrder > 0) {
            // the schema 2 -> 3 migration ran while the save was read; the calendar is valid now
            const auto today = Today();
            for (auto& o : _state.orders) {
                if (o.number == _migrationOrder) o.date = today;
            }
            for (auto& p : _state.postHistory) {
                if (p.order == _migrationOrder) p.date = today;
            }
            for (auto& r : _state.rankHistory) {
                if (r.order == _migrationOrder) r.date = today;
            }
            logger::info("Save migrated to the v0.25 structure: Order No. {}", _migrationOrder);
            _migrationOrder = 0;
        } else if (const auto added = Domain::NewPresetMembers(_preset, _state); !added.empty()) {
            _stateHealth.push_back({ HealthLevel::Info, "health.presetNewMembers", std::to_string(added.size()) });
            logger::info("The preset has {} member(s) unknown to this save", added.size());
        }
        Publish(_state, true);
        InjectFactions("game loaded");
        ApplyHelloChance();
        // v0.25 stations: the slots are saved with the game; rebuild them from the co-save state
        StationSync::SetParkingMarker(_state.parkingMarker);
        StationSync::ResyncSlots();
        CheckStationMarkers();
        SyncStations();
        Refresh();
        if (!_pendingNotice.empty()) {
            RE::SendHUDMessage::ShowHUDMessage(L10n::T(_pendingNotice), nullptr, false);
            _pendingNotice.clear();
        }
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
        auto* postFaction = find("SW_Post");   // rank = post number; personal lines check identity + post

        int injected = 0;
        for (const auto& member : model->roster.members) {
            const auto& npcs = NpcsOf(member);
            if (npcs.empty()) {
                continue;
            }
            const auto it = _npcs.find(member.id);
            const bool active = member.status == Domain::MemberStatus::Active;
            const auto level = model->ranks.LevelOf(member.id);
            const auto postGrade = static_cast<std::int8_t>(model->posts.GradeOf(member.id));
            int        postNum = 0;   // generic posts: their number; custom posts (num 0): the code of their type
            if (const auto* a = model->posts.PostOf(member.id)) {
                if (const auto* post = model->roster.FindPost(a->post)) {
                    postNum = post->num > 0 ? post->num : Domain::Names::PostTypeCode(post->type);
                }
            }
            auto*      identity = member.identityFaction.empty() ? nullptr : find(member.identityFaction);

            for (auto* npc : it->second) {
                // identical result on every pass; removal keeps config changes from leaving stale entries
                for (auto* faction : { warband, rank, grade, postFaction, identity }) {
                    if (faction) {
                        BaseFormFactions::Remove(npc, faction);
                    }
                }
                // identity for every installed member, whatever the status: lines for members
                // who have not joined yet (e.g. Serana) check identity + not in SW_Warband
                if (identity) {
                    BaseFormFactions::Inject(npc, identity, 0);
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
                if (postFaction && postNum > 0) {
                    BaseFormFactions::Inject(npc, postFaction, static_cast<std::int8_t>(postNum));
                }
                ++injected;
            }
        }
        logger::info("Faction sync ({}): {} NPC base forms updated", a_phase, injected);
    }

    const std::vector<RE::TESNPC*>& Warband::NpcsOf(const Domain::Member& a_member)
    {
        auto it = _npcs.find(a_member.id);
        if (it == _npcs.end()) {
            std::vector<RE::TESNPC*> npcs;
            for (const auto& ref : a_member.forms) {
                LookupError error{};
                if (auto* npc = Lookup<RE::TESNPC>(ref, error)) {
                    npcs.push_back(npc);
                }
            }
            it = _npcs.emplace(a_member.id, std::move(npcs)).first;
        }
        return it->second;
    }

    void Warband::ApplyHelloChance()
    {
        const int percent = std::clamp(Settings::Get().helloChance, 0, 100);
        if (!_helloChance) {
            logger::info("SW_HelloChance not found: greetings stay off");
            return;
        }
        _helloChance->value = static_cast<float>(percent);
        logger::info("Greetings (unvoiced): SW_HelloChance = {}", percent);
    }

    void Warband::SetHelloChance(int a_percent)
    {
        const int percent = std::clamp(a_percent, 0, 100);
        SKSE::GetTaskInterface()->AddTask([this, percent]() {
            if (_helloChance) {
                _helloChance->value = static_cast<float>(percent);
                logger::debug("Greetings (unvoiced): SW_HelloChance = {}", percent);
            }
        });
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
        snapshot->health.insert(snapshot->health.end(), _stateHealth.begin(), _stateHealth.end());
        {
            std::string keys;
            for (const auto& h : snapshot->health) {
                keys += std::format("{}{}({})", keys.empty() ? "" : ", ", h.key, h.arg);
            }
            if (keys != _lastHealthLog) {
                logger::info("Health banner: {}", keys.empty() ? "(none)" : keys);
                _lastHealthLog = keys;
            }
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        snapshot->inGame = player && player->GetParentCell();
        snapshot->today = Today();
        if (snapshot->inGame) {
            snapshot->playerLocation = PlayerLocationName();
            if (auto* cell = player->GetParentCell()) {
                snapshot->playerCell = cell->GetName() && *cell->GetName() ? cell->GetName() : cell->GetFormEditorID();
            }
        }

        // loaded actors by base form
        std::unordered_map<const RE::TESNPC*, RE::Actor*> loaded;
        if (snapshot->inGame) {
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                // Index every loaded actor by its base, the reference's base object and the template chain:
                // followers with leveled or templated bases spawn with a generated (FF...) actor base.
                lists->ForEachHighActor([&](RE::Actor* a_actor) {
                    if (!a_actor) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    auto add = [&](const RE::TESForm* a_form) {
                        if (const auto* npc = a_form ? a_form->As<RE::TESNPC>() : nullptr) {
                            loaded.try_emplace(npc, a_actor);
                        }
                    };
                    auto* base = a_actor->GetActorBase();
                    add(base);
                    add(a_actor->GetBaseObject());
                    if (base) {
                        add(base->faceNPC);
                        add(base->GetRootFaceNPC());
                        const RE::TESForm* t = base->baseTemplateForm;
                        for (int depth = 0; t && depth < 8; ++depth) {
                            add(t);
                            const auto* npc = t->As<RE::TESNPC>();
                            t = npc ? npc->baseTemplateForm : nullptr;
                        }
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
        }

        if (const auto model = GetModel()) {
            for (const auto& member : model->roster.members) {
                MemberRuntime runtime;
                (void)NpcsOf(member);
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
                        const bool following = actor->IsPlayerTeammate() || FollowsPlayer(actor);
                        runtime.presence = actor->IsDead() ? Presence::Dead : following ? Presence::Following : Presence::Nearby;
                        if (auto* location = actor->GetCurrentLocation()) {
                            runtime.location = location->GetName();
                        }
                        runtime.loaded = true;
                        runtime.teammate = following;
                        if (Settings::Get().devTools) {
                            if (const auto* pack = actor->GetCurrentPackage()) {
                                const auto* file = pack->GetFile(0);
                                runtime.package = std::format("{}|0x{:06X} (type {})", file ? file->GetFilename() : "?"sv, pack->GetLocalFormID(),
                                    static_cast<int>(pack->packData.packType.get()));
                                if (const char* edid = pack->GetFormEditorID(); edid && *edid) {
                                    runtime.package += std::format(" {}", edid);
                                }
                                static std::unordered_map<std::string, std::string> lastLogged;
                                const auto line = std::format("following={} teammate={} {}", following, actor->IsPlayerTeammate(), runtime.package);
                                if (auto& prev = lastLogged[member.id]; prev != line) {
                                    prev = line;
                                    logger::info("Duty: {} {}", member.id, line);
                                }
                            } else {
                                runtime.package = "-";
                            }
                        }
                        runtime.inCombat = !actor->IsDead() && actor->IsInCombat();
                        if (auto* values = actor->AsActorValueOwner()) {
                            const float max = values->GetPermanentActorValue(RE::ActorValue::kHealth);
                            const float cur = values->GetActorValue(RE::ActorValue::kHealth);
                            runtime.health = actor->IsDead() ? 0.0f : max > 0.0f ? std::clamp(cur / max, 0.0f, 1.0f) : 1.0f;
                        }
                        break;
                    }
                    // v0.25 duty status: a teammate far away (or not indexed above) still counts as on duty
                    if (!runtime.loaded && member.status == Domain::MemberStatus::Active && snapshot->inGame) {
                        if (auto* actor = StationSync::ActorOf(it->second)) {
                            runtime.teammate = actor->IsPlayerTeammate() || FollowsPlayer(actor);
                        }
                    }
                }
                if (_latched.contains(member.id)) {
                    runtime.teammate = true;   // released from her slot because she follows the player
                }
                runtime.exempt = IsExempt(member.id);
                snapshot->members.emplace(member.id, std::move(runtime));
            }
        }
        std::atomic_store(&_runtime, std::shared_ptr<const RuntimeSnapshot>(std::move(snapshot)));
    }
}
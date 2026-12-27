#include "ui/UI.h"

#include "core/Paths.h"
#include "core/Settings.h"
#include "data/PlanImport.h"
#include "game/DevTools.h"
#include "game/Spikes.h"
#include "game/Text.h"
#include "game/Warband.h"
#include "domain/Names.h"
#include "l10n/Localization.h"
#include "ui/Pages.h"

#include "SKSEMenuFramework.h"

namespace SW::UI
{
    namespace
    {
        // v0.31: the Candidates page is a cheat tool, hidden unless Advanced mode is on.
        // The menu framework supports adding/removing entries at runtime, so the setting takes
        // effect immediately - no restart needed.
        // The menu path the page was registered under (empty = not registered). The title is resolved in the
        // language of that moment, so removal must use this exact path, not the current language's title.
        std::string candidatesPath;

        void SyncCandidatesPage()
        {
            const bool want = Settings::Get().advancedMode;
            if (want == !candidatesPath.empty()) {
                return;
            }
            if (want) {
                const std::string section = L10n::T("menu.section");
                const std::string title = L10n::T("menu.candidates");
                SKSEMenuFramework::SetSection(section);
                SKSEMenuFramework::AddSectionItem(title, Pages::Candidates);
                candidatesPath = section + "/" + title;
                logger::info("Candidates page registered (advanced mode on): {}", candidatesPath);
            } else if (SKSEMenuFramework::DeleteSection(candidatesPath)) {
                logger::info("Candidates page removed (advanced mode off): {}", candidatesPath);
                candidatesPath.clear();
            } else {
                // Still registered: keep the path so the next toggle does not add a second copy.
                logger::warn("Candidates page could not be removed: {}", candidatesPath);
            }
        }

        // ------------------------------------------------------------ Overview
        void __stdcall RenderOverview()
        {
            ImGuiMCP::SeparatorText(L10n::T("overview.title"));
            ImGuiMCP::TextWrapped("%s", L10n::T("overview.intro"));
            ImGuiMCP::Spacing();
            ImGuiMCP::Text("%s: %s", L10n::T("overview.version"), SW_VERSION);
            ImGuiMCP::Text("%s: %s (%s)", L10n::T("overview.language"), L10n::LanguageName(L10n::CurrentCode()).c_str(), L10n::CurrentCode().c_str());
            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(L10n::T("overview.sample.title"));
            ImGuiMCP::TextWrapped("%s", L10n::T("overview.sample.line"));
            ImGuiMCP::Spacing();
            ImGuiMCP::TextDisabled("%s", L10n::T("overview.note"));
        }

        // ------------------------------------------------------------ Settings
        std::string saveMessageKey;

        std::string dataMessageKey;

        // ------------------------------------------------------------ warband plans (docs/12 section 11.3), UI thread
        std::vector<Data::PlanFile> planFiles;
        bool                        plansScanned = false;
        int                         planChoice = 0;
        std::string                 planMessageKey;

        std::optional<std::filesystem::path> PlansDir()
        {
            auto dir = Paths::UserDir();
            return dir ? std::optional(*dir / "plans") : std::nullopt;
        }

        void ScanPlans()
        {
            planFiles.clear();
            if (const auto dir = PlansDir()) {
                planFiles = Data::ListPlans(*dir);
                for (const auto& f : planFiles) {
                    logger::info("Plan file {}: {} ({} issue(s))", f.path.filename().string(), f.plan ? f.plan->name : "invalid"s, f.report.issues.size());
                    for (const auto& issue : f.report.issues) {
                        logger::info("  {} {}: {}", issue.code, issue.where, issue.message);
                    }
                }
            }
            plansScanned = true;
            planChoice = std::clamp(planChoice, 0, std::max(0, static_cast<int>(planFiles.size()) - 1));
        }

        std::string PlanLabel(const Data::PlanFile& a_file)
        {
            const auto file = a_file.path.filename().string();
            if (!a_file.plan) {
                return file + "  " + L10n::T("settings.plans.invalid");
            }
            const auto& plan = *a_file.plan;
            const auto  name = Game::Text::IsChinese() && !plan.nameZh.empty() ? plan.nameZh : plan.name;
            return name + "  (" + file + ")";
        }

        void RenderPlans()
        {
            ImGuiMCP::SeparatorText(L10n::T("settings.plans"));
            if (!plansScanned) {
                ScanPlans();
            }
            const auto dir = PlansDir();
            ImGuiMCP::TextWrapped("%s", L10n::Format("settings.plans.help", { { "path", dir ? dir->string() : "?"s } }).c_str());
            if (planFiles.empty()) {
                ImGuiMCP::TextDisabled("%s", L10n::T("settings.plans.none"));
            } else {
                ImGuiMCP::SetNextItemWidth(360.0f);
                if (ImGuiMCP::BeginCombo("##plan", PlanLabel(planFiles[planChoice]).c_str())) {
                    for (int i = 0; i < static_cast<int>(planFiles.size()); ++i) {
                        if (ImGuiMCP::Selectable((PlanLabel(planFiles[i]) + "##plan" + std::to_string(i)).c_str(), i == planChoice)) {
                            planChoice = i;
                            planMessageKey.clear();
                        }
                    }
                    ImGuiMCP::EndCombo();
                }
                const auto& file = planFiles[planChoice];
                ImGuiMCP::SameLine();
                const auto model = Game::Warband::Get().GetModel();
                ImGuiMCP::BeginDisabled(!file.plan || !model || !model->hasState);
                if (ImGuiMCP::Button(L10n::Label("settings.plans.import", "planImport").c_str()) && file.plan) {
                    Game::Warband::Get().Submit(Domain::ImportPlanCmd{ *file.plan });
                    planMessageKey = "settings.plans.imported";
                }
                ImGuiMCP::EndDisabled();
                if (file.plan) {
                    const auto& plan = *file.plan;
                    const auto  description = Game::Text::IsChinese() && !plan.descriptionZh.empty() ? plan.descriptionZh : plan.description;
                    if (!description.empty()) {
                        ImGuiMCP::TextWrapped("%s", description.c_str());
                    }
                    const auto changes = plan.removeUnits.size() + plan.removePosts.size() + plan.units.size() + plan.posts.size();
                    ImGuiMCP::TextDisabled("%s", L10n::Format("settings.plans.summary", { { "structure", plan.hasStructure ? std::to_string(changes) : "-"s },
                                                                                       { "members", std::to_string(plan.members.size()) } }).c_str());
                }
                if (const auto problems = file.report.Count(Domain::Severity::Error) + file.report.Count(Domain::Severity::Warning); problems > 0) {
                    ImGuiMCP::TextColored({ 1.0f, 0.75f, 0.25f, 1.0f }, "%s", L10n::Format("settings.plans.problems", { { "n", std::to_string(problems) } }).c_str());
                }
            }
            if (ImGuiMCP::Button(L10n::Label("settings.plans.refresh", "planRefresh").c_str())) {
                ScanPlans();
                planMessageKey.clear();
            }
            if (!planMessageKey.empty()) {
                ImGuiMCP::SameLine();
                ImGuiMCP::Text("%s", L10n::T(planMessageKey));
            }
        }

        void __stdcall RenderSettings()
        {
            auto& settings = Settings::Get();

            const auto& game = L10n::GameLanguage();
            const auto  autoLabel = L10n::Format("settings.language.auto", { { "game", game.empty() ? "?"s : game } });
            const auto  preview = settings.language == "auto" ? autoLabel : L10n::LanguageName(settings.language);

            if (ImGuiMCP::BeginCombo(L10n::Label("settings.language", "language").c_str(), preview.c_str())) {
                if (ImGuiMCP::Selectable((autoLabel + "##auto").c_str(), settings.language == "auto")) {
                    settings.language = "auto";
                    L10n::Apply(settings.language);
                }
                for (const auto& language : L10n::Available()) {
                    if (ImGuiMCP::Selectable((language.name + "##" + language.code).c_str(), settings.language == language.code)) {
                        settings.language = language.code;
                        L10n::Apply(settings.language);
                    }
                }
                ImGuiMCP::EndCombo();
            }

            ImGuiMCP::Checkbox(L10n::Label("settings.debugLog", "debugLog").c_str(), &settings.debugLog);

            // DLG-04: unvoiced greetings, off by default; the value goes to GLOB SW_HelloChance at once
            // and is saved when the slider is released
            ImGuiMCP::SetNextItemWidth(200.0f);
            if (ImGuiMCP::SliderInt(L10n::Label("settings.helloChance", "helloChance").c_str(), &settings.helloChance, 0, 100, "%d %%")) {
                settings.helloChance = std::clamp(settings.helloChance, 0, 100);
                Game::Warband::Get().SetHelloChance(settings.helloChance);
            }
            if (ImGuiMCP::IsItemDeactivatedAfterEdit()) {
                saveMessageKey = settings.Save() ? "settings.saved" : "settings.saveFailed";
            }
            ImGuiMCP::TextDisabled("%s", L10n::T("settings.helloChance.help"));

            if (ImGuiMCP::Checkbox(L10n::Label("settings.moveDistant", "moveDistant").c_str(), &settings.moveDistantMembers)) {
                saveMessageKey = settings.Save() ? "settings.saved" : "settings.saveFailed";
            }
            ImGuiMCP::TextDisabled("%s", L10n::T("settings.moveDistant.help"));

            if (ImGuiMCP::Checkbox(L10n::Label("settings.advancedMode", "advancedMode").c_str(), &settings.advancedMode)) {
                saveMessageKey = settings.Save() ? "settings.saved" : "settings.saveFailed";
                SyncCandidatesPage();   // takes effect at once, no restart
            }
            ImGuiMCP::TextDisabled("%s", L10n::T("settings.advancedMode.help"));

            if (ImGuiMCP::Checkbox(L10n::Label("settings.feeWaiver", "feeWaiver").c_str(), &settings.feeWaiver)) {
                saveMessageKey = settings.Save() ? "settings.saved" : "settings.saveFailed";
            }
            ImGuiMCP::TextDisabled("%s", L10n::T("settings.feeWaiver.help"));

            if (ImGuiMCP::Button(L10n::Label("settings.save", "save").c_str())) {
                const bool ok = settings.Save();
                spdlog::set_level(settings.debugLog ? spdlog::level::debug : spdlog::level::info);
                saveMessageKey = ok ? "settings.saved" : "settings.saveFailed";
            }
            if (!saveMessageKey.empty()) {
                ImGuiMCP::SameLine();
                ImGuiMCP::Text("%s", L10n::T(saveMessageKey));
            }

            ImGuiMCP::Spacing();
            ImGuiMCP::TextDisabled("%s", L10n::T("settings.restartNote"));

            ImGuiMCP::SeparatorText(L10n::T("settings.data"));
            if (ImGuiMCP::Button(L10n::Label("settings.export", "export").c_str())) {
                SKSE::GetTaskInterface()->AddTask([]() { (void)Game::Warband::Get().ExportState(); });
                dataMessageKey = "settings.exported";
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button(L10n::Label("settings.merge", "merge").c_str())) {
                SKSE::GetTaskInterface()->AddTask([]() { Game::Warband::Get().MergePresetMembers(); });
                dataMessageKey = "settings.merged";
            }
            if (!dataMessageKey.empty()) {
                ImGuiMCP::SameLine();
                ImGuiMCP::Text("%s", L10n::T(dataMessageKey));
            }

            RenderPlans();
        }

        // ------------------------------------------------------------ Developer tools
        char          factionPlugin[64] = "SkyrimWarband.esp";
        std::uint32_t factionId = 0x800;  // SW_Warband
        char          npcPlugin[64] = "SofiaFollower.esp";
        std::uint32_t npcId = 0x0012C4;
        int           factionRank = 0;

        void Submit(DevTools::Action a_action)
        {
            DevTools::FactionRequest request;
            request.faction = { factionPlugin, factionId };
            request.npc = { npcPlugin, npcId };
            request.rank = static_cast<std::int8_t>(std::clamp(factionRank, -1, 127));
            request.action = a_action;
            DevTools::Submit(std::move(request));
        }

        // L10N-07: completeness of the active translation (computed by L10n::Apply)
        void RenderTranslationStatus()
        {
            ImGuiMCP::SeparatorText(L10n::T("dev.l10n.title"));
            const auto& l10n = L10n::CurrentCompleteness();
            if (l10n.isBase) {
                ImGuiMCP::TextWrapped("%s", L10n::T("dev.l10n.base"));
                return;
            }
            const auto lines = {
                L10n::Format("dev.l10n.language", { { "name", L10n::LanguageName(l10n.code) }, { "code", l10n.code } }),
                L10n::Format("dev.l10n.ui", { { "missing", std::to_string(l10n.MissingUi()) }, { "extra", std::to_string(l10n.ExtraUi()) } }),
                L10n::Format("dev.l10n.data", { { "missing", std::to_string(l10n.MissingData()) }, { "extra", std::to_string(l10n.ExtraData()) } }),
                L10n::Format("dev.l10n.version", { { "target", l10n.targetVersion.empty() ? "?"s : l10n.targetVersion }, { "plugin", l10n.pluginVersion },
                                                     { "state", L10n::T(l10n.outdated ? "dev.l10n.outdated" : "dev.l10n.upToDate") } }),
            };
            for (const auto& line : lines) {
                ImGuiMCP::TextWrapped("%s", line.c_str());
            }
            if (!l10n.ui.missing.empty()) {
                std::string keys;
                for (std::size_t i = 0; i < l10n.ui.missing.size() && i < 20; ++i) {
                    keys += (i > 0 ? ", " : "") + l10n.ui.missing[i];
                }
                ImGuiMCP::TextWrapped("%s", L10n::Format("dev.l10n.missingKeys", { { "keys", keys } }).c_str());
            }
        }

        void __stdcall RenderDevTools()
        {
            ImGuiMCP::SeparatorText(L10n::T("dev.title"));
            ImGuiMCP::TextWrapped("%s", L10n::T("dev.help"));
            ImGuiMCP::Spacing();

            ImGuiMCP::InputText(L10n::Label("dev.factionPlugin", "factionPlugin").c_str(), factionPlugin, sizeof(factionPlugin));
            ImGuiMCP::InputScalar(L10n::Label("dev.factionId", "factionId").c_str(), ImGuiMCP::ImGuiDataType_U32, &factionId, nullptr, nullptr, "%06X",
                ImGuiMCP::ImGuiInputTextFlags_CharsHexadecimal);
            ImGuiMCP::InputText(L10n::Label("dev.npcPlugin", "npcPlugin").c_str(), npcPlugin, sizeof(npcPlugin));
            ImGuiMCP::InputScalar(L10n::Label("dev.npcId", "npcId").c_str(), ImGuiMCP::ImGuiDataType_U32, &npcId, nullptr, nullptr, "%06X",
                ImGuiMCP::ImGuiInputTextFlags_CharsHexadecimal);
            ImGuiMCP::InputInt(L10n::Label("dev.rank", "rank").c_str(), &factionRank);

            if (ImGuiMCP::Button(L10n::Label("dev.check", "check").c_str())) {
                Submit(DevTools::Action::Check);
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button(L10n::Label("dev.addActor", "addActor").c_str())) {
                Submit(DevTools::Action::AddActor);
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button(L10n::Label("dev.removeActor", "removeActor").c_str())) {
                Submit(DevTools::Action::RemoveActor);
            }
            if (ImGuiMCP::Button(L10n::Label("dev.addBase", "addBase").c_str())) {
                Submit(DevTools::Action::AddBase);
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button(L10n::Label("dev.removeBase", "removeBase").c_str())) {
                Submit(DevTools::Action::RemoveBase);
            }

            ImGuiMCP::Separator();
            ImGuiMCP::Text("%s:", L10n::T("dev.status"));
            ImGuiMCP::TextWrapped("%s", DevTools::DescribeLastResult().c_str());

            ImGuiMCP::Spacing();

            ImGuiMCP::Spacing();
            RenderTranslationStatus();

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText("S-31 / S-32 / S-34 / S-35 / S-36 probes (dev only)");
            ImGuiMCP::TextWrapped("%s", "DUMP snapshots quest stages / map markers; DUMP sheet reads the member selected on the Roster page (S-37..S-41); MARK anchors the timeline in SkyrimWarband.log. All probe lines carry a [dev] prefix and only exist while devTools=true. Clear before each scenario.");
            if (ImGuiMCP::Button("Clear probe log")) {
                Spikes::ClearDialogueProbes();
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("DUMP quests")) {
                Spikes::DumpQuests();
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("DUMP markers")) {
                Spikes::DumpMarkers();
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("DUMP sheet")) {
                Spikes::DumpSheet(Pages::SelectedMemberId());
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("DUMP classes")) {
                Spikes::DumpClasses();
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("MARK S-40 near")) {
                Spikes::MarkDialogueProbe("S-40 near");
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("MARK S-40 far")) {
                Spikes::MarkDialogueProbe("S-40 far");
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("MARK S-40 teleported")) {
                Spikes::MarkDialogueProbe("S-40 teleported");
            }

            if (ImGuiMCP::Button("MARK S-34 baseline")) {
                Spikes::MarkDialogueProbe("S-34 baseline");
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("MARK S-34 advanced")) {
                Spikes::MarkDialogueProbe("S-34 advanced");
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("MARK S-34 reloaded")) {
                Spikes::MarkDialogueProbe("S-34 reloaded");
            }

            if (ImGuiMCP::Button("MARK S-35 baseline")) {
                Spikes::MarkDialogueProbe("S-35 baseline");
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("MARK S-35 discovered")) {
                Spikes::MarkDialogueProbe("S-35 discovered");
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("MARK S-35 counterexample")) {
                Spikes::MarkDialogueProbe("S-35 counterexample");
            }

            if (ImGuiMCP::Button("MARK S-36 start")) {
                Spikes::MarkDialogueProbe("S-36 start");
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("MARK S-36 end")) {
                Spikes::MarkDialogueProbe("S-36 end");
            }

            // v0.3.1 probes, kept for regression comparison.
            if (ImGuiMCP::Button("MARK purchase")) {
                Spikes::MarkDialogueProbe("purchase");
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("MARK hire")) {
                Spikes::MarkDialogueProbe("hire");
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("MARK gift")) {
                Spikes::MarkDialogueProbe("gift");
            }
            ImGuiMCP::TextWrapped("%s", Spikes::DialogueProbeText().c_str());
        }
    }

    void Register()
    {
        if (!SKSEMenuFramework::IsInstalled()) {
            logger::warn("SKSE Menu Framework is not installed; the warband panel is disabled");
            return;
        }
        // Menu titles are resolved once at load time; page content follows the language setting live.
        SKSEMenuFramework::SetSection(L10n::T("menu.section"));
        SKSEMenuFramework::AddSectionItem(L10n::T("menu.orgTree"), Pages::OrgTree);
        SKSEMenuFramework::AddSectionItem(L10n::T("menu.roster"), Pages::Roster);
        SKSEMenuFramework::AddSectionItem(L10n::T("menu.orders"), Pages::Orders);
        SyncCandidatesPage();   // v0.31: registers the Candidates page when advanced mode is on
        SKSEMenuFramework::AddSectionItem(L10n::T("menu.stations"), Pages::Stations);
        SKSEMenuFramework::AddSectionItem(L10n::T("menu.overview"), RenderOverview);
        SKSEMenuFramework::AddSectionItem(L10n::T("menu.settings"), RenderSettings);
        if (Settings::Get().devTools) {
            SKSEMenuFramework::AddSectionItem(L10n::T("menu.devtools"), RenderDevTools);
        }
        logger::info("Mod Control Panel pages registered");
    }
}
#include "ui/UI.h"

#include "core/Paths.h"
#include "core/Settings.h"
#include "data/PlanImport.h"
#include "game/BaseFormFactions.h"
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
        bool candidatesRegistered{ false };

        void SyncCandidatesPage()
        {
            const bool want = Settings::Get().advancedMode;
            if (want == candidatesRegistered) {
                return;
            }
            const std::string section = L10n::T("menu.section");
            SKSEMenuFramework::SetSection(section);
            if (want) {
                SKSEMenuFramework::AddSectionItem(L10n::T("menu.candidates"), Pages::Candidates);
                logger::info("Candidates page registered (advanced mode on)");
            } else {
                const std::string path = section + "/" + L10n::T("menu.candidates");
                const bool ok = SKSEMenuFramework::DeleteSection(path);
                logger::info("Candidates page removed (advanced mode off): {}", ok);
            }
            candidatesRegistered = want;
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

        void RenderSpikeResults()
        {
            ImGuiMCP::SeparatorText(L10n::T("dev.s10.title"));
            ImGuiMCP::TextWrapped("%s", L10n::T("dev.s10.help"));
            const auto results = Game::BaseFormFactions::SpikeResults();
            if (results.empty()) {
                ImGuiMCP::TextDisabled("%s", L10n::T("dev.s10.none"));
                return;
            }
            for (const auto& r : results) {
                const char* state = r.applied ? L10n::T("dev.s10.applied") : L10n::T("dev.s10.skipped");
                std::string line = std::format("{}  {}  [{}]", r.entry.label, r.entry.npc.ToString(), state);
                if (!r.applied) {
                    line += std::format(" ({} / {})", Game::ToString(r.factionError), Game::ToString(r.npcError));
                }
                if (r.templated) {
                    line += std::string("  ") + L10n::T("dev.s10.templated");
                }
                ImGuiMCP::BulletText("%s", line.c_str());
            }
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
            RenderSpikeResults();

            ImGuiMCP::Spacing();
            RenderTranslationStatus();

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText("S-31 / S-32 dialogue probes");
            ImGuiMCP::TextWrapped("%s", "Topic selection and gold transfers are logged here while Developer Tools is on. Select the existing report topic, then hire a paid follower.");
            if (ImGuiMCP::Button("Clear probe log")) {
                Spikes::ClearDialogueProbes();
            }
            ImGuiMCP::SameLine();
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
        // ------------------------------------------------------------ v0.2 spikes (S-11, S-12, S-14, S-16)
        char s12Npc[96] = "SofiaFollower.esp|0x0012C4";
        int  s12Faction = 2;  // 0 SW_Warband, 1 SW_Rank, 2 SW_PostGrade
        int  s12Rank = 1;
        bool s14Confirmed = false;
        int  s14Count = 0;

        void __stdcall RenderSpikes()
        {
            // 4.1 co-save state (replaces the S-11 probe)
            Pages::RenderHealthBanner();
            ImGuiMCP::SeparatorText("Co-save state (work package 4.1)");
            if (const auto model = Game::Warband::Get().GetModel(); model && model->hasState) {
                const auto& st = model->state;
                ImGuiMCP::Text("schema %d, preset %s %s, members %d (+%d enlisted in game), assignments %d, grants %d",
                    st.schemaVersion, st.presetId.c_str(), st.presetVersion.c_str(), static_cast<int>(st.members.size()), static_cast<int>(st.extraMembers.size()),
                    static_cast<int>(st.assignments.size()), static_cast<int>(st.grants.size()));
                ImGuiMCP::Text("orders %d (next No. %d), post history %d, rank history %d", static_cast<int>(st.orders.size()), st.nextOrder,
                    static_cast<int>(st.postHistory.size()), static_cast<int>(st.rankHistory.size()));
                for (const auto& o : st.orders) {
                    std::string args;
                    for (const auto& [k, v] : o.args) {
                        args += std::format(" {}={}", k, v);
                    }
                    ImGuiMCP::BulletText("No. %d  day %.1f (%d-%02d-%02d)  %s%s", o.number, o.date.days, o.date.year, o.date.month + 1, o.date.day,
                        std::string(Domain::Names::ToName(o.kind)).c_str(), args.c_str());
                }
            } else {
                ImGuiMCP::TextDisabled("No save loaded yet.");
            }
            if (ImGuiMCP::Button("Merge new preset members##st")) {
                SKSE::GetTaskInterface()->AddTask([]() { Game::Warband::Get().MergePresetMembers(); });
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("Export state##st")) {
                SKSE::GetTaskInterface()->AddTask([]() { (void)Game::Warband::Get().ExportState(); });
            }

            // S-21 / S-22 stations (v0.25)
            ImGuiMCP::SeparatorText("S-21 / S-22 station spike");
            ImGuiMCP::TextWrapped("Station marker: %s", Spikes::StationText().c_str());
            if (ImGuiMCP::Button("Set test station here##s21")) {
                Spikes::StationHere();
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("Post crosshair target##s21")) {
                Spikes::StationPostTarget();
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("Unpost all##s21")) {
                Spikes::StationUnpostAll();
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("Go to station##s21")) {
                Spikes::StationGoTo();
            }
            if (ImGuiMCP::Button("Refresh status##s21")) {
                Spikes::StationRefreshStatus();
            }
            ImGuiMCP::TextWrapped("%s", Spikes::StationStatus().c_str());
            ImGuiMCP::TextDisabled("Steps: stand where the station should be -> Set test station here. Look at a follower, F1 -> Post crosshair target. Dismiss her (follower framework) and watch her walk back and sandbox.");

            // S-12
            ImGuiMCP::SeparatorText("S-12 runtime faction rank on a loaded NPC");
            ImGuiMCP::InputText("NPC (plugin|id)##s12", s12Npc, sizeof(s12Npc));
            static const char* kFactions[] = { "SW_Warband", "SW_Rank", "SW_PostGrade" };
            if (ImGuiMCP::BeginCombo("Faction##s12", kFactions[s12Faction])) {
                for (int i = 0; i < 3; ++i) {
                    if (ImGuiMCP::Selectable(kFactions[i], i == s12Faction)) {
                        s12Faction = i;
                    }
                }
                ImGuiMCP::EndCombo();
            }
            ImGuiMCP::InputInt("Rank##s12", &s12Rank);
            if (ImGuiMCP::Button("Set base-form rank##s12")) {
                Spikes::SetBaseRank(s12Npc, kFactions[s12Faction], std::clamp(s12Rank, 0, 127));
            }
            ImGuiMCP::TextWrapped("%s", Spikes::LastRankProbe().c_str());
            ImGuiMCP::TextDisabled("Sofia: SW_PostGrade 1 -> her personal line still shows (post grade is not part of her condition); 0 -> no change either. Use a generic member (Toccata) with SW_PostGrade 3 -> squad-leader line expected.");

            // S-14
            ImGuiMCP::SeparatorText("S-14 modal popup and textures");
            if (ImGuiMCP::Button("Open confirm dialog##s14")) {
                ImGuiMCP::OpenPopup("Confirm order##s14popup");
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::Text("confirmed %d time(s)%s", s14Count, s14Confirmed ? " (last: confirmed)" : "");
            if (ImGuiMCP::BeginPopupModal("Confirm order##s14popup", nullptr, ImGuiMCP::ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGuiMCP::Text("Order No. 1: appoint Sofia as Director of Intelligence.");
                ImGuiMCP::TextColored({ 1.0f, 0.75f, 0.25f, 1.0f }, "Warning: under-ranked for the post.");
                if (ImGuiMCP::Button("Confirm##s14")) {
                    s14Confirmed = true;
                    ++s14Count;
                    ImGuiMCP::CloseCurrentPopup();
                }
                ImGuiMCP::SameLine();
                if (ImGuiMCP::Button("Cancel##s14")) {
                    s14Confirmed = false;
                    ImGuiMCP::CloseCurrentPopup();
                }
                ImGuiMCP::EndPopup();
            }
            auto png = SKSEMenuFramework::LoadTexture("Data\\Interface\\SkyrimWarband\\portraits\\_spike.png", { 96, 96 });
            auto svg = SKSEMenuFramework::LoadTexture("Data\\Interface\\SkyrimWarband\\portraits\\_spike.svg", { 96, 96 });
            ImGuiMCP::Text("PNG: %s   SVG: %s", png ? "loaded" : "FAILED", svg ? "loaded" : "FAILED");
            if (png) {
                ImGuiMCP::Image(png, { 96, 96 });
                ImGuiMCP::SameLine();
            }
            if (svg) {
                ImGuiMCP::Image(svg, { 96, 96 });
            }

            // S-16
            ImGuiMCP::SeparatorText("S-16 crosshair target");
            if (const auto t = Spikes::LastCrosshairTarget()) {
                ImGuiMCP::Text("Last crosshair (event): %s  %s  actor=%s candidate=%s  %.0fs ago", t->name.c_str(), t->form.c_str(), t->isActor ? "yes" : "no",
                    t->isFollowerCandidate ? "yes" : "no", t->secondsAgo);
            } else {
                ImGuiMCP::Text("Last crosshair (event): none");
            }
            if (ImGuiMCP::Button("Read CrosshairPickData now##s16")) {
                Spikes::QueryPickTarget();
            }
            ImGuiMCP::SameLine();
            if (const auto t = Spikes::LastPickQuery()) {
                ImGuiMCP::Text("%s  %s", t->name.c_str(), t->form.c_str());
            } else {
                ImGuiMCP::Text("none");
            }
            ImGuiMCP::TextDisabled("Steps: look at an NPC, press F1 at once, open this page.");

            // S-13
            ImGuiMCP::SeparatorText("S-13 generated GLOB / BOOK / Hello / conditions");
            if (ImGuiMCP::Button("Give specimen book##s13")) {
                Spikes::GiveS13Book();
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("SWS_Flag = 0##s13")) {
                Spikes::SetS13Global(1, 0.0f);
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("SWS_Flag = 1##s13")) {
                Spikes::SetS13Global(1, 1.0f);
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("Hello chance 0##s13")) {
                Spikes::SetS13Global(0, 0.0f);
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("Hello chance 100##s13")) {
                Spikes::SetS13Global(0, 100.0f);
            }
            ImGuiMCP::TextWrapped("%s", Spikes::S13Status().c_str());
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
            SKSEMenuFramework::AddSectionItem("Spikes v0.2", RenderSpikes);
        }
        logger::info("Mod Control Panel pages registered");
    }
}
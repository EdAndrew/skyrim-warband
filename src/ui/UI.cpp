#include "ui/UI.h"

#include "core/Settings.h"
#include "game/BaseFormFactions.h"
#include "game/DevTools.h"
#include "l10n/Localization.h"
#include "ui/Pages.h"

#include "SKSEMenuFramework.h"

namespace SW::UI
{
    namespace
    {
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

        std::string RankSchemeName(std::string_view a_scheme)
        {
            return L10n::T(std::string("rank.scheme.") + std::string(a_scheme));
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

            static constexpr std::array<std::string_view, 3> kSchemes{ "A", "B", "C" };
            if (ImGuiMCP::BeginCombo(L10n::Label("settings.rankScheme", "rankScheme").c_str(), RankSchemeName(settings.rankScheme).c_str())) {
                for (const auto scheme : kSchemes) {
                    if (ImGuiMCP::Selectable((RankSchemeName(scheme) + "##" + std::string(scheme)).c_str(), settings.rankScheme == scheme)) {
                        settings.rankScheme = scheme;
                    }
                }
                ImGuiMCP::EndCombo();
            }

            ImGuiMCP::Checkbox(L10n::Label("settings.debugLog", "debugLog").c_str(), &settings.debugLog);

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
        SKSEMenuFramework::AddSectionItem(L10n::T("menu.overview"), RenderOverview);
        SKSEMenuFramework::AddSectionItem(L10n::T("menu.settings"), RenderSettings);
        if (Settings::Get().devTools) {
            SKSEMenuFramework::AddSectionItem(L10n::T("menu.devtools"), RenderDevTools);
        }
        logger::info("Mod Control Panel pages registered");
    }
}
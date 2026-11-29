#include "SKSEMenuFramework.h"   // copy from QTR-Modding/SKSE-Menu-Framework-3 into include/

namespace
{
    void __stdcall RenderMain()
    {
        ImGuiMCP::SeparatorText("My Mod");
        ImGuiMCP::Text("Version %s", MOD_VERSION);
    }

    void OnMessage(SKSE::MessagingInterface::Message* a_message)
    {
        switch (a_message->type) {
        case SKSE::MessagingInterface::kDataLoaded:   // all plugins loaded: resolve forms, inject factions, health checks
            logger::info("Game data loaded");
            break;
        case SKSE::MessagingInterface::kPostLoadGame: // a save was loaded: re-apply runtime base-form changes
        case SKSE::MessagingInterface::kNewGame:
            break;
        default:
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse);
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    if (SKSEMenuFramework::IsInstalled()) {
        SKSEMenuFramework::SetSection("My Mod");
        SKSEMenuFramework::AddSectionItem("Overview", RenderMain);
    }
    logger::info("My Mod {} loaded", MOD_VERSION);
    return true;
}

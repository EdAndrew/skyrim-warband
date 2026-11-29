#include "Localization.h"
#include "Settings.h"
#include "UI.h"

namespace
{
    void OnMessage(SKSE::MessagingInterface::Message* a_message)
    {
        if (a_message->type == SKSE::MessagingInterface::kDataLoaded) {
            logger::info("Game data loaded");
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse);

    auto& settings = SW::Settings::Get();
    settings.Load();
    spdlog::set_level(settings.debugLog ? spdlog::level::debug : spdlog::level::info);

    SW::L10n::Init();
    SW::L10n::Apply(settings.language);

    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    SW::UI::Register();

    logger::info("Skyrim Warband {} loaded", SW_VERSION);
    return true;
}

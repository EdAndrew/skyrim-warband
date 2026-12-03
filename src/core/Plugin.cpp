#include "core/Settings.h"
#include "game/BaseFormFactions.h"
#include "game/Candidates.h"
#include "game/DialogueWatch.h"
#include "game/FeeWaiver.h"
#include "game/Spikes.h"
#include "game/Warband.h"
#include "l10n/Localization.h"
#include "ui/UI.h"

namespace
{
    void OnMessage(SKSE::MessagingInterface::Message* a_message)
    {
        switch (a_message->type) {
        case SKSE::MessagingInterface::kDataLoaded:
            logger::info("Game data loaded");
            SW::Game::Warband::Get().OnDataLoaded();
            SW::Game::DialogueWatch::Install();   // v0.31: "join my warband" topic -> EnlistCmd
            SW::Game::FeeWaiver::Install();       // v0.31: refund a member's re-hire fee
            SW::Game::Candidates::InstallCrosshair();
            if (SW::Settings::Get().devTools) {
                SW::Spikes::InstallCrosshairWatcher();
                SW::Spikes::InstallDialogueProbes();   // S-31 / S-32
            }
            if (SW::Settings::Get().devTools) {
                SW::Game::BaseFormFactions::RunSpikeInjection("data loaded");
            }
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
            // Loading a save restores changed base forms (including their faction lists),
            // so base form injection has to be applied again after every load.
            if (SW::Settings::Get().devTools) {
                SW::Game::BaseFormFactions::RunSpikeInjection("post load game");
            }
            SW::Game::Warband::Get().OnGameLoaded();
            break;
        case SKSE::MessagingInterface::kNewGame:
            if (SW::Settings::Get().devTools) {
                SW::Game::BaseFormFactions::RunSpikeInjection("new game");
            }
            SW::Game::Warband::Get().OnGameLoaded();
            break;
        default:
            break;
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

    SW::Game::Warband::Get().Load();
    SW::Game::Warband::Get().InstallCoSave();

    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    SW::UI::Register();

    logger::info("Skyrim Warband {} loaded", SW_VERSION);
    return true;
}
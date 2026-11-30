#pragma once

// Items handed to the player from the panel (DOC-01: the Warband Regulations book).
namespace SW::Game::Items
{
    // Any thread: queues a main-thread task that adds one copy of SW_RegulationsBook
    // (resolved through esp_forms.json) to the player and shows a HUD message.
    void GiveRegulationsBook();
}

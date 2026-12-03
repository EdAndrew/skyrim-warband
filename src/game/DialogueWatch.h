#pragma once

// v0.31 narrative enlistment. A pure-data topic asks the NPC to join; the DLL executes the
// EnlistCmd when the player picks it. Install after kDataLoaded (ESP forms must be available).
namespace SW::Game::DialogueWatch
{
    void Install();
}

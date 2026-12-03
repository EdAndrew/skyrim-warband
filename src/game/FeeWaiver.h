#pragma once

// v0.31 FR-04: a member who is charged to follow the player again gets the fee refunded.
// The vanilla hire dialogue owns the gold transfer, so we watch the event and pay it back.
namespace SW::Game::FeeWaiver
{
    void Install();   // after kDataLoaded
}

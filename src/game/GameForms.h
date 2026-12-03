#pragma once

#include <cstdint>

// Form ids of the base game that the warband relies on.
namespace SW::Game
{
    inline constexpr std::uint32_t kPlayerRef = 0x00000014;   // the player reference
    inline constexpr std::uint32_t kGoldBase = 0x0000000F;    // Gold001 (Skyrim.esm)
}

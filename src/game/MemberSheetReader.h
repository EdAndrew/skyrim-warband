#pragma once

#include <string>
#include <vector>

#include "domain/MemberSheet.h"

// 0.3.3 member sheet reader. Everything here touches RE:: objects: main thread only. The result is
// plain data (no pointers), so it can be published as an immutable snapshot to the UI thread.
// Never invents a value: what cannot be read stays known=false / absent.
namespace SW::Game::MemberSheetReader
{
    struct Target
    {
        std::vector<RE::TESNPC*> npcs;           // the member's resolved base forms
        RE::Actor*               actor{ nullptr };   // her persistent actor, loaded or not; null = not found
    };

    // Reads the sheet. a_today is Calendar::GetDaysPassed, stored as capturedDay.
    [[nodiscard]] Domain::MemberSheet Collect(const std::string& a_memberId, const Target& a_target, float a_today);

    // Developer probes S-37..S-41: one line per fact, comparing the independent ways of reading the
    // same thing (record vs live, perk array vs HasPerk scan, record vs added vs race spells) and
    // timing every stage. Only called from the Developer Tools page.
    [[nodiscard]] std::vector<std::string> Diagnose(const std::string& a_memberId, const Target& a_target, float a_today);
}

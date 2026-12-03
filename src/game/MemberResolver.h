#pragma once

#include <string_view>
#include <vector>

#include "domain/FormRef.h"
#include "game/Warband.h"

// Maps a live actor to the roster. One implementation for every feature that needs it (enlistment in
// dialogue, fee refunds, the live status refresh), so a fix to the matching applies everywhere.
namespace SW::Game::MemberResolver
{
    // Every NPC base that stands for this actor: its own base, the reference's base object, the face NPC,
    // the root face NPC and the template chain (depth 8). Followers with leveled or templated bases spawn
    // with a generated (FF......) base, so matching on GetActorBase() alone misses them.
    [[nodiscard]] std::vector<const RE::TESNPC*> BasesOf(RE::Actor* a_actor);

    // The roster member whose NPC forms include any base of the actor (null = not in the roster).
    [[nodiscard]] const Domain::Member* FindMember(const Model& a_model, RE::Actor* a_actor);

    // The form that identifies the actor across sessions: the first base that is defined in a plugin
    // (generated FF...... bases do not exist after a reload). Empty = none found.
    [[nodiscard]] std::optional<Domain::FormRef> StableFormOf(RE::Actor* a_actor);

    // People only: dogs, horses and summons are never recruited. Checked on the race keywords.
    [[nodiscard]] bool IsNpc(RE::Actor* a_actor);
}

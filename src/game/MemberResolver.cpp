#include "game/MemberResolver.h"

#include <algorithm>

#include "game/FormLookup.h"

namespace SW::Game::MemberResolver
{
    namespace
    {
        constexpr int kMaxTemplateDepth = 8;
    }

    std::vector<const RE::TESNPC*> BasesOf(RE::Actor* a_actor)
    {
        std::vector<const RE::TESNPC*> bases;
        if (!a_actor) {
            return bases;
        }
        const auto add = [&](const RE::TESForm* a_form) {
            const auto* npc = a_form ? a_form->As<RE::TESNPC>() : nullptr;
            if (npc && std::ranges::find(bases, npc) == bases.end()) {
                bases.push_back(npc);
            }
        };
        auto* base = a_actor->GetActorBase();
        add(base);
        add(a_actor->GetBaseObject());
        if (base) {
            add(base->faceNPC);
            add(base->GetRootFaceNPC());
            const RE::TESForm* t = base->baseTemplateForm;
            for (int depth = 0; t && depth < kMaxTemplateDepth; ++depth) {
                add(t);
                const auto* npc = t->As<RE::TESNPC>();
                t = npc ? npc->baseTemplateForm : nullptr;
            }
        }
        return bases;
    }

    const Domain::Member* FindMember(const Model& a_model, RE::Actor* a_actor)
    {
        const auto bases = BasesOf(a_actor);
        if (bases.empty()) {
            return nullptr;
        }
        for (const auto& member : a_model.roster.members) {
            for (const auto& ref : member.forms) {
                LookupError error{};
                const auto* npc = Lookup<RE::TESNPC>(ref, error);
                if (npc && std::ranges::find(bases, npc) != bases.end()) {
                    return &member;
                }
            }
        }
        return nullptr;
    }

    std::optional<Domain::FormRef> StableFormOf(RE::Actor* a_actor)
    {
        for (const auto* npc : BasesOf(a_actor)) {
            const auto* file = npc->GetFile(0);
            if (file && (npc->GetFormID() >> 24) != 0xFF) {
                return Domain::FormRef{ std::string(file->GetFilename()), npc->GetLocalFormID() };
            }
        }
        return std::nullopt;
    }

    bool IsNpc(RE::Actor* a_actor)
    {
        return a_actor && a_actor->HasKeywordString("ActorTypeNPC");
    }
}

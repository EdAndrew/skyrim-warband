#include "game/MemberSheetReader.h"

#include "core/Json.h"
#include "core/Paths.h"
#include "game/ClassRulesStore.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <unordered_map>
#include <unordered_set>

namespace SW::Game::MemberSheetReader
{
    namespace
    {
        using Domain::PerkEntry;
        using Domain::SheetPath;
        using Domain::SpellEntry;
        using Domain::SpellKind;
        using Domain::StatValue;

        using Clock = std::chrono::steady_clock;

        double MsSince(Clock::time_point a_start)
        {
            return std::chrono::duration<double, std::milli>(Clock::now() - a_start).count();
        }

        // Stable skill index 0..17 -> ActorValue. TESNPC::Skills order matches kOneHanded(6)..kEnchanting(23).
        RE::ActorValue SkillAV(int a_index)
        {
            return static_cast<RE::ActorValue>(static_cast<int>(RE::ActorValue::kOneHanded) + a_index);
        }

        int SkillIndexOf(RE::ActorValue a_av)
        {
            const int index = static_cast<int>(a_av) - static_cast<int>(RE::ActorValue::kOneHanded);
            return index >= 0 && index < Domain::kSkillCount ? index : -1;
        }

        std::string NameOf(RE::ActorValue a_av)
        {
            if (auto* info = RE::ActorValueList::GetActorValueInfo(a_av)) {
                if (const char* name = info->GetFullName(); name && *name) return name;
            }
            return {};
        }

        const std::vector<std::string>& SkillNames()
        {
            static std::vector<std::string> names;   // main thread only; the game's language does not change at runtime
            if (names.empty()) {
                for (int i = 0; i < Domain::kSkillCount; ++i) names.push_back(NameOf(SkillAV(i)));
            }
            return names;
        }

        // perk -> skill index, built once from the skill perk trees (BFS from each tree root).
        // Also counts the perks of every tree: the class inference needs "how much of the tree she owns".
        std::array<int, Domain::kSkillCount>& TreeSizesMutable()
        {
            static std::array<int, Domain::kSkillCount> sizes{};
            return sizes;
        }

        const std::unordered_map<const RE::BGSPerk*, int>& PerkTrees()
        {
            static std::unordered_map<const RE::BGSPerk*, int> map;
            static bool                                        built = false;
            if (built) return map;
            built = true;
            for (int i = 0; i < Domain::kSkillCount; ++i) {
                auto* info = RE::ActorValueList::GetActorValueInfo(SkillAV(i));
                if (!info || !info->perkTree) continue;
                std::vector<const RE::BGSSkillPerkTreeNode*> stack{ info->perkTree };
                std::unordered_set<const RE::BGSSkillPerkTreeNode*> seen;
                while (!stack.empty()) {
                    const auto* node = stack.back();
                    stack.pop_back();
                    if (!node || !seen.insert(node).second) continue;
                    if (node->perk && map.try_emplace(node->perk, i).second) ++TreeSizesMutable()[static_cast<std::size_t>(i)];
                    for (const auto* child : node->children) stack.push_back(child);
                }
            }
            return map;
        }

        // The plugin that first defined the form (not the last one that overrode it).
        std::string SourceOf(const RE::TESForm* a_form)
        {
            if (!a_form) return {};
            if (const auto* file = a_form->GetFile(0)) return std::string(file->GetFilename());
            return {};
        }

        // The text the game's own menus show, with <...> tokens resolved by the game. Cached per form:
        // descriptions do not change during a session and building one allocates.
        template <class T>
        std::string DescriptionOf(T* a_form)
        {
            if (!a_form) return {};
            static std::unordered_map<RE::FormID, std::string> cache;
            const auto id = a_form->GetFormID();
            if (const auto it = cache.find(id); it != cache.end()) return it->second;
            std::string text;
            RE::BSString buffer;
            a_form->GetDescription(buffer, a_form);
            if (const char* raw = buffer.c_str()) text = raw;
            cache.emplace(id, text);
            return text;
        }

        // Most spells have an empty DESC: the game's own magic menu shows the effect descriptions instead,
        // with <mag> / <dur> / <area> filled from each effect. Build the same text from the effects.
        std::string EffectsText(const RE::MagicItem* a_item)
        {
            std::string out;
            if (!a_item) return out;
            for (const auto* effect : a_item->effects) {
                if (!effect || !effect->baseEffect) continue;
                std::string line;
                if (const char* raw = effect->baseEffect->magicItemDescription.c_str(); raw && *raw) {
                    line = Domain::ExpandEffectText(raw, effect->effectItem.magnitude, static_cast<int>(effect->effectItem.duration),
                        static_cast<int>(effect->effectItem.area));
                }
                if (line.empty()) {
                    if (const char* name = effect->baseEffect->GetFullName(); name && *name) line = name;
                }
                if (line.empty()) continue;
                if (!out.empty()) out += '\n';
                out += line;
                if (out.size() > 600) break;
            }
            return out;
        }

        std::string SpellDescription(RE::SpellItem* a_spell)
        {
            static std::unordered_map<RE::FormID, std::string> cache;
            const auto id = a_spell->GetFormID();
            if (const auto it = cache.find(id); it != cache.end()) return it->second;
            auto text = DescriptionOf(a_spell);
            if (text.empty()) text = EffectsText(a_spell);
            cache.emplace(id, text);
            return text;
        }

        // Keywords come from data/.../sheet_internal.json so other mods' helper names can be added without a rebuild.
        const std::vector<std::string>& InternalKeywords()
        {
            static std::vector<std::string> keywords;
            static bool                     loaded = false;
            if (loaded) return keywords;
            loaded = true;
            if (const auto doc = Json::Read(Paths::DataDir() / "sheet_internal.json"); doc && doc->contains("keywords") && (*doc)["keywords"].is_array()) {
                for (const auto& k : (*doc)["keywords"]) {
                    if (k.is_string() && !k.get<std::string>().empty()) keywords.push_back(k.get<std::string>());
                }
            }
            if (keywords.empty()) keywords = Domain::DefaultInternalKeywords();
            return keywords;
        }

        // Every effect is flagged "hide in UI": the game itself keeps it out of the active-effects list.
        bool AllEffectsHidden(const RE::MagicItem* a_item)
        {
            if (!a_item || a_item->effects.empty()) return false;
            for (const auto* effect : a_item->effects) {
                if (!effect || !effect->baseEffect) return false;
                if (!effect->baseEffect->data.flags.all(RE::EffectSetting::EffectSettingData::Flag::kHideInUI)) return false;
            }
            return true;
        }

        // The perk filter the page uses everywhere: a perk the player would see in a perk menu.
        bool ShownPerk(const RE::BGSPerk* a_perk)
        {
            return a_perk && a_perk->data.playable && !a_perk->data.hidden && !a_perk->data.trait;
        }

        StatValue ReadStat(RE::ActorValueOwner* a_owner, RE::ActorValue a_av)
        {
            StatValue v;
            if (!a_owner) return v;
            v.current   = a_owner->GetActorValue(a_av);
            v.permanent = a_owner->GetPermanentActorValue(a_av);
            v.base      = a_owner->GetBaseActorValue(a_av);
            v.known     = true;
            return v;
        }

        SpellKind KindOf(RE::MagicSystem::SpellType a_type)
        {
            using T = RE::MagicSystem::SpellType;
            switch (a_type) {
                case T::kSpell: return SpellKind::Spell;
                case T::kPower: return SpellKind::Power;
                case T::kLesserPower: return SpellKind::LesserPower;
                case T::kAbility: return SpellKind::Ability;
                case T::kVoicePower: return SpellKind::Shout;
                default: return SpellKind::Other;
            }
        }

        // A spell the sheet should list: castables, powers and abilities; not diseases, potions, scrolls...
        bool Listable(RE::MagicSystem::SpellType a_type)
        {
            const auto kind = KindOf(a_type);
            return kind != SpellKind::Other;
        }

        // Tags that tell WHAT a spell does, taken from its effects: the game's own data, not names, so they
        // hold for any mod and any language. Only castable spells are tagged.
        std::vector<std::string> SpellTags(const RE::SpellItem* a_spell)
        {
            std::vector<std::string> tags;
            if (!a_spell) return tags;
            const auto add = [&](const char* a_tag) {
                if (std::ranges::find(tags, a_tag) == tags.end()) tags.emplace_back(a_tag);
            };
            using Arch = RE::EffectSetting::Archetype;
            for (const auto* effect : a_spell->effects) {
                const auto* base = effect ? effect->baseEffect : nullptr;
                if (!base) continue;
                switch (base->data.resistVariable) {
                    case RE::ActorValue::kResistFire: add("fire"); break;
                    case RE::ActorValue::kResistFrost: add("frost"); break;
                    case RE::ActorValue::kResistShock: add("shock"); break;
                    default: break;
                }
                switch (base->GetArchetype()) {
                    case Arch::kTurnUndead: add("undeadHunt"); break;
                    case Arch::kReanimate: add("necro"); break;
                    case Arch::kBanish: add("daedra"); break;
                    case Arch::kValueModifier:
                    case Arch::kPeakValueModifier:
                        if (base->data.primaryAV == RE::ActorValue::kHealth && !base->IsHostile() && !base->IsDetrimental()) add("heal");
                        break;
                    default: break;
                }
            }
            return tags;
        }

        SpellEntry MakeSpell(RE::SpellItem* a_spell, RE::Actor* a_actor, const char* a_origin)
        {
            SpellEntry e;
            if (const char* name = a_spell->GetFullName(); name && *name) e.name = name;
            e.kind        = KindOf(a_spell->GetSpellType());
            e.origin      = a_origin;
            e.source      = SourceOf(a_spell);
            e.description = SpellDescription(a_spell);
            // Abilities only: powers and spells are things the player can actually use.
            e.internal = e.kind == SpellKind::Ability &&
                         (Domain::IsInternalName(e.name, InternalKeywords()) || (AllEffectsHidden(a_spell) && e.description.empty()));
            if (e.kind == SpellKind::Spell) {
                e.tags = SpellTags(a_spell);
                const int skill = SkillIndexOf(a_spell->GetAssociatedSkill());
                e.schoolSkill = skill;
                if (skill >= 0) e.school = SkillNames()[static_cast<std::size_t>(skill)];
                if (a_actor) e.cost = a_spell->CalculateMagickaCost(a_actor);
            }
            return e;
        }

        // ---- perks ----------------------------------------------------------------------------
        PerkEntry MakePerk(RE::BGSPerk* a_perk, int a_rank)
        {
            PerkEntry e;
            if (const char* name = a_perk->GetFullName(); name && *name) e.name = name;
            e.description   = DescriptionOf(a_perk);
            e.source        = SourceOf(a_perk);
            if (const char* edid = a_perk->GetFormEditorID(); edid && *edid) e.editorId = edid;
            e.internal      = Domain::IsInternalName(e.name, InternalKeywords());
            e.requiredLevel = a_perk->data.level;
            e.numRanks      = std::max<int>(1, a_perk->data.numRanks);
            e.rank          = std::clamp(a_rank, 1, e.numRanks);
            const auto& trees = PerkTrees();
            if (const auto it = trees.find(a_perk); it != trees.end()) {
                e.treeSkill = it->second;
                e.tree      = SkillNames()[static_cast<std::size_t>(it->second)];
            }
            e.tags = Domain::TagsForPerk(e, ClassRulesStore::Get());
            return e;
        }

        // Path A: the NPC record's perk array (what the plugin says). Same visibility filter as the scan.
        std::vector<PerkEntry> PerksFromRecord(const RE::TESNPC* a_npc)
        {
            std::vector<PerkEntry> out;
            if (!a_npc || !a_npc->perks) return out;
            for (std::uint32_t i = 0; i < a_npc->perkCount; ++i) {
                const auto& data = a_npc->perks[i];
                if (ShownPerk(data.perk)) out.push_back(MakePerk(data.perk, data.currentRank + 1));
            }
            return out;
        }

        // Path B: every perk, asked of the live actor. Finds perks added after load by scripts or mods.
        // Field finding (2026-12-27, S-40): while the actor's 3D is NOT loaded HasPerk answers false for
        // everything, so this path alone would make a far-away follower look perk-less. Callers must
        // merge it with Path A, never use it alone.
        std::vector<PerkEntry> PerksFromScan(RE::Actor* a_actor, const RE::TESNPC* a_npc)
        {
            std::vector<PerkEntry> out;
            auto*                  data = RE::TESDataHandler::GetSingleton();
            if (!a_actor || !data) return out;
            std::unordered_map<const RE::BGSPerk*, int> recorded;
            if (a_npc && a_npc->perks) {
                for (std::uint32_t i = 0; i < a_npc->perkCount; ++i) {
                    if (a_npc->perks[i].perk) recorded[a_npc->perks[i].perk] = a_npc->perks[i].currentRank + 1;
                }
            }
            for (auto* perk : data->GetFormArray<RE::BGSPerk>()) {
                if (!ShownPerk(perk) || !a_actor->HasPerk(perk)) continue;
                const auto it = recorded.find(perk);
                out.push_back(MakePerk(perk, it != recorded.end() ? it->second : 1));
            }
            return out;
        }

        // Record first, then whatever the live scan adds on top (same perk never twice).
        std::vector<PerkEntry> PerksMerged(RE::Actor* a_actor, const RE::TESNPC* a_npc)
        {
            auto out = PerksFromRecord(a_npc);
            std::unordered_set<std::string> seen;
            for (const auto& p : out) seen.insert(p.source + "|" + p.name);
            for (auto& p : PerksFromScan(a_actor, a_npc)) {
                if (seen.insert(p.source + "|" + p.name).second) out.push_back(std::move(p));
            }
            return out;
        }

        // ---- spells ---------------------------------------------------------------------------
        void AddSpellData(const RE::TESSpellList::SpellData* a_list, RE::Actor* a_actor, const char* a_origin,
                          std::vector<SpellEntry>& a_spells, std::vector<SpellEntry>& a_shouts, int& a_leveled)
        {
            if (!a_list) return;
            for (std::uint32_t i = 0; i < a_list->numSpells; ++i) {
                auto* spell = a_list->spells ? a_list->spells[i] : nullptr;
                if (spell && Listable(spell->GetSpellType())) a_spells.push_back(MakeSpell(spell, a_actor, a_origin));
            }
            for (std::uint32_t i = 0; i < a_list->numShouts; ++i) {
                auto* shout = a_list->shouts ? a_list->shouts[i] : nullptr;
                if (!shout) continue;
                SpellEntry e;
                if (const char* name = shout->GetFullName(); name && *name) e.name = name;
                e.kind        = SpellKind::Shout;
                e.origin      = a_origin;
                e.source      = SourceOf(shout);
                e.description = DescriptionOf(shout);
                a_shouts.push_back(std::move(e));
            }
            a_leveled += static_cast<int>(a_list->numlevSpells);
        }

        bool Contains(const std::vector<SpellEntry>& a_list, const SpellEntry& a_entry)
        {
            return std::ranges::any_of(a_list, [&](const SpellEntry& e) { return e.name == a_entry.name && e.kind == a_entry.kind; });
        }

        void Merge(std::vector<SpellEntry>& a_into, std::vector<SpellEntry>&& a_from)
        {
            for (auto& e : a_from) {
                if (!e.name.empty() && !Contains(a_into, e)) a_into.push_back(std::move(e));
            }
        }

        const RE::TESNPC* BaseNpc(const Target& a_target)
        {
            if (a_target.actor) {
                if (const auto* base = a_target.actor->GetActorBase()) return base;
            }
            return a_target.npcs.empty() ? nullptr : a_target.npcs.front();
        }
    }

    Domain::MemberSheet Collect(const std::string& a_memberId, const Target& a_target, float a_today)
    {
        Domain::MemberSheet sheet;
        sheet.memberId    = a_memberId;
        sheet.capturedDay = a_today;

        auto*             actor = a_target.actor;
        const RE::TESNPC* npc   = BaseNpc(a_target);
        if (!npc && !actor) return sheet;   // Unavailable: nothing to read

        (void)PerkTrees();   // builds the tree map and the tree sizes once
        sheet.treeSizes = TreeSizesMutable();

        // ---- personal -------------------------------------------------------------------------
        sheet.level       = actor ? actor->GetLevel() : npc->GetLevel();
        sheet.levelScaled = npc && npc->HasPCLevelMult();
        if (npc) {
            if (auto* race = const_cast<RE::TESNPC*>(npc)->GetRace()) {
                if (const char* name = race->GetFullName(); name && *name) sheet.race = name;
            }
            sheet.sex = npc->IsFemale() ? "female" : "male";
        }
        sheet.dead = actor && actor->IsDead();

        // ---- attributes and skills ------------------------------------------------------------
        auto* owner = actor ? actor->AsActorValueOwner() : nullptr;
        if (owner) {
            sheet.health      = ReadStat(owner, RE::ActorValue::kHealth);
            sheet.magicka     = ReadStat(owner, RE::ActorValue::kMagicka);
            sheet.stamina     = ReadStat(owner, RE::ActorValue::kStamina);
            sheet.carryWeight = ReadStat(owner, RE::ActorValue::kCarryWeight);
            sheet.armor       = ReadStat(owner, RE::ActorValue::kDamageResist);
            // The game gives no display name to magic / poison / disease resistance, so the sheet names all six itself.
            const std::pair<const char*, RE::ActorValue> resists[]{
                { "fire", RE::ActorValue::kResistFire },
                { "frost", RE::ActorValue::kResistFrost },
                { "shock", RE::ActorValue::kResistShock },
                { "magic", RE::ActorValue::kResistMagic },
                { "poison", RE::ActorValue::kPoisonResist },
                { "disease", RE::ActorValue::kResistDisease },
            };
            for (const auto& [key, av] : resists) {
                sheet.resistances.emplace_back(key, ReadStat(owner, av));
            }
            for (int i = 0; i < Domain::kSkillCount; ++i) {
                Domain::SkillEntry e;
                e.skill = i;
                e.name  = SkillNames()[static_cast<std::size_t>(i)];
                e.value = ReadStat(owner, SkillAV(i));
                sheet.skills.push_back(std::move(e));
            }
            sheet.source = Domain::SheetSource::Live;
        } else if (npc) {
            // No actor: the record's skill values only. No live modifiers, no attributes.
            for (int i = 0; i < Domain::kSkillCount; ++i) {
                Domain::SkillEntry e;
                e.skill         = i;
                e.name          = SkillNames()[static_cast<std::size_t>(i)];
                const float v   = npc->playerSkills.values[i];
                e.value.current = e.value.permanent = e.value.base = v;
                e.value.known   = true;
                sheet.skills.push_back(std::move(e));
            }
            sheet.source = Domain::SheetSource::BaseOnly;
        }

        // ---- perks: record + live scan merged. The scan only works while her 3D is loaded, so without it
        //      the sheet says honestly that it only knows the record.
        sheet.perks    = PerksMerged(actor, npc);
        sheet.perkPath = actor && actor->Is3DLoaded() ? SheetPath::Scan : SheetPath::Record;

        // ---- spells: record + added at runtime + race ------------------------------------------
        std::vector<SpellEntry> spells, shouts;
        int                     leveled = 0;
        if (auto* base = const_cast<RE::TESNPC*>(npc)) {
            AddSpellData(base->GetSpellList(), actor, "record", spells, shouts, leveled);
            if (auto* race = base->GetRace()) AddSpellData(race->actorEffects, actor, "race", spells, shouts, leveled);
        }
        if (actor) {
            std::vector<SpellEntry> added;
            for (auto* spell : actor->GetActorRuntimeData().addedSpells) {
                if (spell && Listable(spell->GetSpellType())) added.push_back(MakeSpell(spell, actor, "added"));
            }
            Merge(spells, std::move(added));
        }
        Domain::TidySpells(spells, sheet.perks);
        sheet.spells                 = std::move(spells);
        sheet.shouts                 = std::move(shouts);
        sheet.unexpandedLeveledLists = leveled;
        sheet.spellPath              = actor ? SheetPath::Scan : SheetPath::Record;
        return sheet;
    }

    std::vector<std::string> Diagnose(const std::string& a_memberId, const Target& a_target, float a_today)
    {
        std::vector<std::string> out;
        const auto               line = [&](std::string a_text) { out.push_back(std::move(a_text)); };

        auto*             actor = a_target.actor;
        const RE::TESNPC* npc   = BaseNpc(a_target);
        line(std::format("S-40: member={} npcs={} actor={} base=0x{:08X} baseIsGenerated={}", a_memberId, a_target.npcs.size(),
            actor ? "found" : "none", npc ? npc->GetFormID() : 0u, npc && (npc->GetFormID() >> 24) == 0xFF ? 1 : 0));
        if (actor) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            line(std::format("S-40: actor=0x{:08X} loaded3D={} disabled={} dead={} teammate={} distToPlayer={:.0f}", actor->GetFormID(),
                actor->Is3DLoaded() ? 1 : 0, actor->IsDisabled() ? 1 : 0, actor->IsDead() ? 1 : 0, actor->IsPlayerTeammate() ? 1 : 0,
                player ? actor->GetDistance(player, true, true) : -1.0f));
        }
        if (!npc && !actor) {
            line("S-37: nothing to read (no NPC form, no actor)");
            return out;
        }

        // S-37: level and values, live vs record
        auto t0 = Clock::now();
        line(std::format("S-37: level live={} record={} pcLevelMult={} race='{}' sex={}", actor ? actor->GetLevel() : 0,
            npc ? npc->GetLevel() : 0, npc && npc->HasPCLevelMult() ? 1 : 0,
            npc && const_cast<RE::TESNPC*>(npc)->GetRace() && const_cast<RE::TESNPC*>(npc)->GetRace()->GetFullName()
                ? const_cast<RE::TESNPC*>(npc)->GetRace()->GetFullName() : "?",
            npc ? (npc->IsFemale() ? "female" : "male") : "?"));
        if (auto* owner = actor ? actor->AsActorValueOwner() : nullptr) {
            const auto stat = [&](const char* a_label, RE::ActorValue a_av) {
                line(std::format("S-37: av {} cur={:.1f} perm={:.1f} base={:.1f} mod(temp)={:.1f}", a_label, owner->GetActorValue(a_av),
                    owner->GetPermanentActorValue(a_av), owner->GetBaseActorValue(a_av),
                    actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, a_av)));
            };
            stat("health", RE::ActorValue::kHealth);
            stat("magicka", RE::ActorValue::kMagicka);
            stat("stamina", RE::ActorValue::kStamina);
            stat("carry", RE::ActorValue::kCarryWeight);
            stat("armor", RE::ActorValue::kDamageResist);
            stat("fire", RE::ActorValue::kResistFire);
            for (int i = 0; i < Domain::kSkillCount; ++i) {
                const auto av = SkillAV(i);
                line(std::format("S-37: skill[{}] '{}' cur={:.1f} perm={:.1f} base={:.1f} record={}", i, SkillNames()[static_cast<std::size_t>(i)],
                    owner->GetActorValue(av), owner->GetPermanentActorValue(av), owner->GetBaseActorValue(av),
                    npc ? static_cast<int>(npc->playerSkills.values[i]) : -1));
            }
        } else {
            line("S-37: no ActorValueOwner (record skills only)");
        }
        const double statsMs = MsSince(t0);

        // S-38: three ways to know a perk
        t0 = Clock::now();
        const auto recordPerks = PerksFromRecord(npc);
        const auto mergedPerks = PerksMerged(actor, npc);
        const double recordMs  = MsSince(t0);
        t0 = Clock::now();
        const auto scanPerks = PerksFromScan(actor, npc);
        const double scanMs  = MsSince(t0);
        std::unordered_set<std::string> recordNames, scanNames;
        for (const auto& p : recordPerks) recordNames.insert(p.name);
        for (const auto& p : scanPerks) scanNames.insert(p.name);
        std::string onlyRecord, onlyScan;
        for (const auto& n : recordNames) if (!scanNames.contains(n)) onlyRecord += (onlyRecord.empty() ? "" : ", ") + n;
        for (const auto& n : scanNames) if (!recordNames.contains(n)) onlyScan += (onlyScan.empty() ? "" : ", ") + n;
        line(std::format("S-38: perks record(filtered)={} scan={} merged={} loaded3D={} onlyInRecord=[{}] onlyInScan=[{}]", recordPerks.size(),
            actor ? static_cast<int>(scanPerks.size()) : -1, mergedPerks.size(), actor && actor->Is3DLoaded() ? 1 : 0, onlyRecord, onlyScan));
        std::size_t treeMapped = 0;
        for (const auto& p : mergedPerks) if (p.treeSkill >= 0) ++treeMapped;
        line(std::format("S-38: perkTree map entries={} mappedInList={}/{}", PerkTrees().size(), treeMapped, mergedPerks.size()));
        for (const auto& p : mergedPerks) {
            std::string tags;
            for (const auto& tag : p.tags) tags += (tags.empty() ? "" : ",") + tag;
            line(std::format("S-42: perk '{}' edid={} tree='{}' tags=[{}] internal={} desc='{}'", p.name, p.editorId, p.tree, tags, p.internal ? 1 : 0,
                p.description.substr(0, 80)));
            line(std::format("S-38: perk '{}' tree='{}' src={} internal={} level={} rank={}/{} desc='{}'", p.name, p.tree, p.source, p.internal ? 1 : 0,
                p.requiredLevel, p.rank, p.numRanks, p.description.substr(0, 120)));
        }

        // S-39: spells by source
        t0 = Clock::now();
        std::vector<SpellEntry> recordSpells, recordShouts, raceSpells, raceShouts, added;
        int                     recordLeveled = 0, raceLeveled = 0;
        if (auto* base = const_cast<RE::TESNPC*>(npc)) {
            AddSpellData(base->GetSpellList(), actor, "record", recordSpells, recordShouts, recordLeveled);
            if (auto* race = base->GetRace()) AddSpellData(race->actorEffects, actor, "race", raceSpells, raceShouts, raceLeveled);
        }
        if (actor) {
            for (auto* spell : actor->GetActorRuntimeData().addedSpells) {
                if (spell && Listable(spell->GetSpellType())) added.push_back(MakeSpell(spell, actor, "added"));
            }
        }
        const double spellMs = MsSince(t0);
        line(std::format("S-39: spells record={} added={} race={} shouts={}/{} leveledLists record={} race={}", recordSpells.size(),
            added.size(), raceSpells.size(), recordShouts.size(), raceShouts.size(), recordLeveled, raceLeveled));
        const auto dumpSpells = [&](const std::vector<SpellEntry>& a_list) {
            for (const auto& s : a_list) {
                std::string tags;
                for (const auto& tag : s.tags) tags += (tags.empty() ? "" : ",") + tag;
                line(std::format("S-43: spell '{}' kind={} school='{}' tags=[{}]", s.name, static_cast<int>(s.kind), s.school, tags));
                line(std::format("S-39: {} '{}' kind={} school='{}' cost={:.0f} src={} internal={} desc='{}'", s.origin, s.name, static_cast<int>(s.kind),
                    s.school, s.cost, s.source, s.internal ? 1 : 0, s.description.substr(0, 120)));
            }
        };
        dumpSpells(recordSpells);
        dumpSpells(added);
        dumpSpells(raceSpells);
        // HasSpell cross-check on everything listed
        if (actor) {
            int checked = 0, agreed = 0;
            const auto check = [&](const std::vector<SpellEntry>& a_list, RE::TESSpellList::SpellData* a_data) {
                if (!a_data) return;
                for (std::uint32_t i = 0; i < a_data->numSpells; ++i) {
                    auto* spell = a_data->spells ? a_data->spells[i] : nullptr;
                    if (!spell) continue;
                    ++checked;
                    if (actor->HasSpell(spell)) ++agreed;
                }
                (void)a_list;
            };
            check(recordSpells, const_cast<RE::TESNPC*>(npc)->GetSpellList());
            line(std::format("S-39: HasSpell agrees on {}/{} record spells", agreed, checked));
        }

        // S-41: timings
        t0 = Clock::now();
        const auto sheet = Collect(a_memberId, a_target, a_today);
        const double collectMs = MsSince(t0);
        line(std::format("S-41: ms stats={:.3f} perkRecord={:.3f} perkScan={:.3f} spells={:.3f} | Collect total={:.3f} (perkTrees warm)", statsMs,
            recordMs, scanMs, spellMs, collectMs));
        {
            const auto cls = Domain::Infer(sheet, ClassRulesStore::Get());
            std::string top;
            for (const auto& e : cls.evidence) top += std::format("{}{}={:.2f}(skill {:.0f}, perks {})", top.empty() ? "" : " ", e.line, e.score, e.skill, e.perks);
            std::string branches;
            for (const auto& [id, n] : cls.branches) branches += std::format("{}{}={}", branches.empty() ? "" : ",", id, n);
            std::string path;
            for (const auto& id : cls.path) path += (path.empty() ? "" : "/") + id;
            line(std::format("S-44: class id={} path={} reason={} conf={:.2f} lowLevel={} top=[{}] branches=[{}]", cls.id, path, cls.reason,
                cls.confidence, cls.lowLevel ? 1 : 0, top, branches));
        }
        line(std::format("S-41: sheet source={} level={} skills={} perks={}({}) spells={}({}) shouts={} leveled={}",
            static_cast<int>(sheet.source), sheet.level, sheet.skills.size(), sheet.perks.size(), static_cast<int>(sheet.perkPath),
            sheet.spells.size(), static_cast<int>(sheet.spellPath), sheet.shouts.size(), sheet.unexpandedLeveledLists));
        return out;
    }
}

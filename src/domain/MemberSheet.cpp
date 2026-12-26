#include "domain/MemberSheet.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace SW::Domain
{
    namespace
    {
        constexpr std::array<std::string_view, kSkillCount> kSkillKeys{
            "oneHanded", "twoHanded", "archery", "block", "smithing", "heavyArmor",
            "lightArmor", "pickpocket", "lockpicking", "sneak", "alchemy", "speech",
            "alteration", "conjuration", "destruction", "illusion", "restoration", "enchanting",
        };

        int TreeOrder(int a_skill)
        {
            return a_skill < 0 || a_skill >= kSkillCount ? kSkillCount : a_skill;   // "other" last
        }

        int KindOrder(SpellKind a_kind)
        {
            switch (a_kind) {
                case SpellKind::Spell: return 0;
                case SpellKind::Power: return 1;
                case SpellKind::LesserPower: return 2;
                case SpellKind::Ability: return 3;
                case SpellKind::Shout: return 4;
                default: return 5;
            }
        }
    }

    SkillGroup SkillGroupOf(int a_skill)
    {
        if (a_skill < 6) return SkillGroup::Combat;
        if (a_skill < 12) return SkillGroup::Stealth;
        return SkillGroup::Magic;
    }

    std::string_view SkillKey(int a_skill)
    {
        return a_skill >= 0 && a_skill < kSkillCount ? kSkillKeys[static_cast<std::size_t>(a_skill)] : std::string_view{};
    }

    float Delta(const StatValue& a_value)
    {
        return a_value.known ? a_value.current - a_value.permanent : 0.0f;
    }

    std::string FormatStat(const StatValue& a_value)
    {
        if (!a_value.known) return "-";
        const float delta = Delta(a_value);
        if (std::fabs(delta) < 0.5f) return std::format("{:.0f}", a_value.current);
        return std::format("{:.0f} ({}{:.0f})", a_value.current, delta > 0 ? "+" : "-", std::fabs(delta));
    }

    std::string FormatPair(const StatValue& a_value)
    {
        if (!a_value.known) return "-";
        return std::format("{:.0f} / {:.0f}", a_value.current, a_value.permanent);
    }

    int AgeDays(float a_today, float a_captured)
    {
        if (a_captured < 0.0f || a_today < a_captured) return 0;
        return static_cast<int>(a_today - a_captured);
    }

    std::vector<PerkGroup> GroupPerks(std::vector<PerkEntry> a_perks)
    {
        std::ranges::stable_sort(a_perks, [](const PerkEntry& a, const PerkEntry& b) {
            if (TreeOrder(a.treeSkill) != TreeOrder(b.treeSkill)) return TreeOrder(a.treeSkill) < TreeOrder(b.treeSkill);
            if (a.requiredLevel != b.requiredLevel) return a.requiredLevel < b.requiredLevel;
            return a.name < b.name;
        });
        std::vector<PerkGroup> out;
        for (auto& perk : a_perks) {
            const int order = TreeOrder(perk.treeSkill);
            if (out.empty() || TreeOrder(out.back().treeSkill) != order) {
                PerkGroup group;
                group.tree      = order == kSkillCount ? std::string{} : perk.tree;
                group.treeSkill = order == kSkillCount ? -1 : perk.treeSkill;
                out.push_back(std::move(group));
            }
            out.back().perks.push_back(std::move(perk));
        }
        return out;
    }

    std::vector<SpellGroup> GroupSpells(std::vector<SpellEntry> a_spells)
    {
        const auto schoolOrder = [](const SpellEntry& a) {
            return a.kind == SpellKind::Spell ? TreeOrder(a.schoolSkill) : kSkillCount;   // only spells split by school
        };
        std::ranges::stable_sort(a_spells, [&](const SpellEntry& a, const SpellEntry& b) {
            if (KindOrder(a.kind) != KindOrder(b.kind)) return KindOrder(a.kind) < KindOrder(b.kind);
            if (schoolOrder(a) != schoolOrder(b)) return schoolOrder(a) < schoolOrder(b);
            return a.name < b.name;
        });
        std::vector<SpellGroup> out;
        for (auto& spell : a_spells) {
            const bool schooled = spell.kind == SpellKind::Spell;   // only spells are split by school
            const int  order    = schooled ? TreeOrder(spell.schoolSkill) : kSkillCount;
            if (out.empty() || out.back().kind != spell.kind || TreeOrder(out.back().schoolSkill) != order) {
                SpellGroup group;
                group.kind        = spell.kind;
                group.school      = order == kSkillCount ? std::string{} : spell.school;
                group.schoolSkill = order == kSkillCount ? -1 : spell.schoolSkill;
                out.push_back(std::move(group));
            }
            out.back().spells.push_back(std::move(spell));
        }
        return out;
    }

    std::vector<const SkillEntry*> SkillsOf(const MemberSheet& a_sheet, SkillGroup a_group)
    {
        std::vector<const SkillEntry*> out;
        for (const auto& skill : a_sheet.skills) {
            if (SkillGroupOf(skill.skill) == a_group) out.push_back(&skill);
        }
        std::ranges::stable_sort(out, {}, &SkillEntry::skill);
        return out;
    }
}

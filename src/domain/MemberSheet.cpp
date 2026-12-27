#include "domain/MemberSheet.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <unordered_set>

namespace SW::Domain
{
    namespace
    {
        constexpr std::array<std::string_view, kSkillCount> kSkillKeys{
            "oneHanded", "twoHanded", "archery", "block", "smithing", "heavyArmor",
            "lightArmor", "pickpocket", "lockpicking", "sneak", "alchemy", "speech",
            "alteration", "conjuration", "destruction", "illusion", "restoration", "enchanting",
        };

        std::string Lower(std::string_view a_text)
        {
            std::string out(a_text);
            std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        // 0 = base game, 1 = mod, 2 = unknown source
        int SourceClass(std::string_view a_source)
        {
            if (a_source.empty()) return 2;
            return IsBaseGamePlugin(a_source) ? 0 : 1;
        }

        bool SourceLess(const std::string& a, const std::string& b)
        {
            if (SourceClass(a) != SourceClass(b)) return SourceClass(a) < SourceClass(b);
            return Lower(a) < Lower(b);
        }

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

    bool IsInternalName(std::string_view a_name, const std::vector<std::string>& a_keywords)
    {
        if (a_name.empty()) return false;
        const auto name = Lower(a_name);
        for (const auto& keyword : a_keywords) {
            if (!keyword.empty() && name.find(Lower(keyword)) != std::string::npos) return true;
        }
        return false;
    }

    const std::vector<std::string>& DefaultInternalKeywords()
    {
        static const std::vector<std::string> keywords{ "controller", "monitor", "registration", "adjuster", "framework", "manager",
            "handler", "控制器", "监视器", "监控器", "注册", "调节器" };
        return keywords;
    }

    InternalCounts CountInternal(const MemberSheet& a_sheet)
    {
        InternalCounts counts;
        for (const auto& perk : a_sheet.perks) counts.perks += perk.internal ? 1 : 0;
        for (const auto& spell : a_sheet.spells) counts.spells += spell.internal ? 1 : 0;
        return counts;
    }

    bool IsBaseGamePlugin(std::string_view a_plugin)
    {
        const auto name = Lower(a_plugin);
        for (const std::string_view official : { "skyrim.esm", "update.esm", "dawnguard.esm", "hearthfires.esm", "dragonborn.esm" }) {
            if (name == official) return true;
        }
        return name.starts_with("cc") && (name.ends_with(".esl") || name.ends_with(".esm") || name.ends_with(".esp"));   // Creation Club
    }

    std::vector<PerkGroup> GroupPerks(std::vector<PerkEntry> a_perks)
    {
        std::ranges::stable_sort(a_perks, [](const PerkEntry& a, const PerkEntry& b) {
            const bool ta = a.treeSkill >= 0, tb = b.treeSkill >= 0;
            if (ta != tb) return ta;   // skill-tree perks first
            if (ta) {
                if (a.treeSkill != b.treeSkill) return a.treeSkill < b.treeSkill;
            } else if (a.source != b.source) {
                return SourceLess(a.source, b.source);   // outside the trees: keep one mod's perks together
            }
            if (a.requiredLevel != b.requiredLevel) return a.requiredLevel < b.requiredLevel;
            return a.name < b.name;
        });
        std::vector<PerkGroup> out;
        for (auto& perk : a_perks) {
            const bool inTree    = perk.treeSkill >= 0;
            const bool sameGroup = !out.empty() && (inTree ? out.back().treeSkill == perk.treeSkill : out.back().treeSkill < 0);
            if (!sameGroup) {
                PerkGroup group;
                group.treeSkill = inTree ? perk.treeSkill : -1;
                group.tree      = inTree ? perk.tree : std::string{};
                out.push_back(std::move(group));
            }
            out.back().perks.push_back(std::move(perk));
        }
        return out;
    }

    std::vector<SpellGroup> GroupSpells(std::vector<SpellEntry> a_spells)
    {
        std::ranges::stable_sort(a_spells, [](const SpellEntry& a, const SpellEntry& b) {
            if (TreeOrder(a.schoolSkill) != TreeOrder(b.schoolSkill)) return TreeOrder(a.schoolSkill) < TreeOrder(b.schoolSkill);
            return a.name < b.name;
        });
        std::vector<SpellGroup> out;
        for (auto& spell : a_spells) {
            const int order = TreeOrder(spell.schoolSkill);
            if (out.empty() || TreeOrder(out.back().schoolSkill) != order) {
                SpellGroup group;
                group.kind        = SpellKind::Spell;
                group.school      = order == kSkillCount ? std::string{} : spell.school;
                group.schoolSkill = order == kSkillCount ? -1 : spell.schoolSkill;
                out.push_back(std::move(group));
            }
            out.back().spells.push_back(std::move(spell));
        }
        return out;
    }

    SpellSections SplitSpells(std::vector<SpellEntry> a_spells)
    {
        SpellSections out;
        for (auto& spell : a_spells) {
            switch (spell.kind) {
                case SpellKind::Spell: out.spells.push_back(std::move(spell)); break;
                case SpellKind::Power:
                case SpellKind::LesserPower: out.powers.push_back(std::move(spell)); break;
                default: out.abilities.push_back(std::move(spell)); break;
            }
        }
        const auto byPluginThenName = [](const SpellEntry& a, const SpellEntry& b) {
            if (a.source != b.source) return SourceLess(a.source, b.source);
            return a.name < b.name;
        };
        std::ranges::stable_sort(out.powers, byPluginThenName);
        std::ranges::stable_sort(out.abilities, byPluginThenName);
        return out;
    }

    std::string ExpandEffectText(std::string_view a_text, float a_magnitude, int a_duration, int a_area)
    {
        const auto number = [](float v) {
            return std::fabs(v - std::round(v)) < 0.05f ? std::format("{:.0f}", v) : std::format("{:.1f}", v);
        };
        std::string out;
        for (std::size_t i = 0; i < a_text.size();) {
            if (a_text[i] == '<') {
                if (const auto end = a_text.find('>', i); end != std::string_view::npos) {
                    const auto token = Lower(a_text.substr(i + 1, end - i - 1));
                    if (token == "mag") out += number(a_magnitude);
                    else if (token == "dur") out += std::to_string(a_duration);
                    else if (token == "area") out += std::to_string(a_area);
                    // any other token is dropped: an unresolved <...> must not reach the screen
                    i = end + 1;
                    continue;
                }
            }
            out += a_text[i++];
        }
        return out;
    }

    int TidySpells(std::vector<SpellEntry>& a_spells, const std::vector<PerkEntry>& a_perks)
    {
        std::unordered_set<std::string> seen;
        std::erase_if(a_spells, [&](const SpellEntry& s) {
            return !seen.insert(std::format("{}|{}|{}", static_cast<int>(s.kind), s.source, s.name)).second;
        });
        std::unordered_set<std::string> perkNames;
        for (const auto& perk : a_perks) {
            if (!perk.name.empty()) perkNames.insert(perk.name);
        }
        int count = 0;
        for (auto& s : a_spells) {
            s.perkGranted = s.kind == SpellKind::Ability && perkNames.contains(s.name);
            if (s.perkGranted) ++count;
        }
        return count;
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

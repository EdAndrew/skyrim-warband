#include "domain/ClassInference.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

namespace SW::Domain
{
    namespace
    {
        constexpr int kDefaultTreeSize = 24;   // used when a tree's size is unknown, so an unknown tree still scales

        std::string Lower(std::string_view a_text)
        {
            std::string out(a_text);
            std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        bool Contains(const std::string& a_lowerText, const std::string& a_word)
        {
            return !a_word.empty() && a_lowerText.find(Lower(a_word)) != std::string::npos;
        }

        float Clamp01(float a_v)
        {
            return std::clamp(a_v, 0.0f, 1.0f);
        }

        struct LineScore
        {
            const ClassLine* line{ nullptr };
            float            skillNorm{ 0.0f };
            float            perkNorm{ 0.0f };
            float            score{ 0.0f };
            float            decision{ 0.0f };   // score + hysteresis bonus, used only to order and compare
            float            mainSkill{ 0.0f };
            int              mainPerks{ 0 };
        };

        float SkillNorm(float a_value, const ClassParams& a_p)
        {
            return a_value < a_p.minSkill ? 0.0f : Clamp01((a_value - 15.0f) / 85.0f);
        }

        LineScore Score(const ClassLine& a_line, const ClassInput& a_in, const ClassParams& a_p)
        {
            LineScore out;
            out.line = &a_line;
            float weight = 0.0f, skillSum = 0.0f, perkSum = 0.0f, bestWeight = -1.0f;
            for (const auto& [key, w] : a_line.skills) {
                const int index = SkillIndexOf(key);
                if (index < 0 || w <= 0.0f) continue;
                const auto  i = static_cast<std::size_t>(index);
                const float size = static_cast<float>(a_in.treeSize[i] > 0 ? a_in.treeSize[i] : kDefaultTreeSize);
                weight += w;
                // A skill under the minimum does not count at all: neither its level nor its perks (perks without a
                // trained skill behind them are noise, e.g. a script-added perk on an untrained follower).
                if (a_in.skill[i] >= a_p.minSkill) {
                    skillSum += w * SkillNorm(a_in.skill[i], a_p);
                    perkSum += w * Clamp01(static_cast<float>(a_in.perkCount[i]) / std::max(1.0f, size * a_p.perkSaturation));
                }
                if (w > bestWeight) {
                    bestWeight = w;
                    out.mainSkill = a_in.skill[i];
                    out.mainPerks = a_in.perkCount[i];
                }
            }
            if (weight <= 0.0f) return out;
            out.skillNorm = skillSum / weight;
            out.perkNorm  = perkSum / weight;
            // Skills carry the score; perks are a bonus on top. A young follower has few perks, and the old
            // 60/40 split capped a perk-less follower at 60%: Lydia with one-handed 39 and no perks was an "adventurer".
            out.score     = out.skillNorm * (1.0f - a_p.perkBonus + a_p.perkBonus * out.perkNorm);
            out.decision  = out.score;
            return out;
        }

        // tree:<skill> | perkTag:<tag>[@<skill>] | spellTag:<tag>
        int EvidenceCount(const std::string& a_ref, const ClassInput& a_in)
        {
            const auto colon = a_ref.find(':');
            if (colon == std::string::npos) return 0;
            const auto kind = a_ref.substr(0, colon);
            const auto rest = a_ref.substr(colon + 1);
            if (kind == "tree") {
                const int index = SkillIndexOf(rest);
                return index < 0 ? 0 : a_in.perkCount[static_cast<std::size_t>(index)];
            }
            const auto& map = kind == "perkTag" ? a_in.perkTags : a_in.spellTags;
            if (kind != "perkTag" && kind != "spellTag") return 0;
            const auto it = map.find(rest);
            return it == map.end() ? 0 : it->second;
        }

        const ClassHybrid* FindHybrid(const ClassRules& a_rules, const std::string& a_a, const std::string& a_b)
        {
            for (const auto& h : a_rules.hybrids) {
                if (h.of.size() != 2) continue;
                if ((h.of[0] == a_a && h.of[1] == a_b) || (h.of[0] == a_b && h.of[1] == a_a)) return &h;
            }
            return nullptr;
        }

        // A line whose skills include all of another line's skills (and more) is the more specific reading:
        // a ranger (sneak + archery) is an archer who also sneaks. Used only to break a tie, never to override a lead.
        bool Subsumes(const ClassLine& a_wide, const ClassLine& a_narrow)
        {
            if (a_wide.skills.size() <= a_narrow.skills.size()) return false;
            for (const auto& [key, w] : a_narrow.skills) {
                const bool found = std::ranges::any_of(a_wide.skills, [&](const auto& p) { return p.first == key; });
                if (!found) return false;
            }
            return true;
        }

        float Confidence(float a_best, float a_second)
        {
            return Clamp01(Clamp01((a_best - a_second) / 0.4f) * 0.6f + Clamp01(a_best) * 0.4f);
        }

        // Which line names a branch hangs under, in the order the rules list the lines.
        std::size_t LineOrder(const ClassRules& a_rules, const std::string& a_id)
        {
            for (std::size_t i = 0; i < a_rules.lines.size(); ++i) {
                if (a_rules.lines[i].id == a_id) return i;
            }
            return a_rules.lines.size();
        }
    }

    int SkillIndexOf(std::string_view a_key)
    {
        for (int i = 0; i < kSkillCount; ++i) {
            if (SkillKey(i) == a_key) return i;
        }
        return -1;
    }

    std::vector<std::string> TagsForPerk(const PerkEntry& a_perk, const ClassRules& a_rules)
    {
        std::vector<std::string> tags;
        const auto               edid = Lower(a_perk.editorId);
        const auto               text = Lower(a_perk.name + "\n" + a_perk.description);
        for (const auto& rule : a_rules.perkTags) {
            bool hit = false;
            for (const auto& id : rule.editorIds) {
                if (Contains(edid, id)) { hit = true; break; }
            }
            if (!hit) {
                for (const auto& word : rule.keywords) {
                    if (Contains(text, word)) { hit = true; break; }
                }
            }
            if (hit && std::ranges::find(tags, rule.tag) == tags.end()) tags.push_back(rule.tag);
        }
        return tags;
    }

    ClassInput BuildClassInput(const MemberSheet& a_sheet)
    {
        ClassInput in;
        in.level = a_sheet.level;
        for (const auto& skill : a_sheet.skills) {
            if (skill.skill >= 0 && skill.skill < kSkillCount && skill.value.known) {
                in.skill[static_cast<std::size_t>(skill.skill)] = skill.value.current;
            }
        }
        in.treeSize = a_sheet.treeSizes;
        for (const auto& perk : a_sheet.perks) {
            if (perk.internal) continue;   // a mod's helper perk says nothing about what she is good at
            if (perk.treeSkill >= 0 && perk.treeSkill < kSkillCount) ++in.perkCount[static_cast<std::size_t>(perk.treeSkill)];
            for (const auto& tag : perk.tags) {
                ++in.perkTags[tag];
                if (perk.treeSkill >= 0) ++in.perkTags[tag + "@" + std::string(SkillKey(perk.treeSkill))];
            }
        }
        for (const auto& spell : a_sheet.spells) {
            if (spell.internal) continue;
            for (const auto& tag : spell.tags) ++in.spellTags[tag];
        }
        return in;
    }

    ClassResult Infer(const MemberSheet& a_sheet, const ClassRules& a_rules, const ClassResult* a_previous)
    {
        return Infer(BuildClassInput(a_sheet), a_rules, a_previous);
    }

    ClassResult Infer(const ClassInput& a_in, const ClassRules& a_rules, const ClassResult* a_previous)
    {
        const auto& P = a_rules.params;
        ClassResult result;
        result.id = "adventurer";
        result.path = { "adventurer" };
        result.reason = "insufficient";

        float topSkill = 0.0f;
        for (const float v : a_in.skill) topSkill = std::max(topSkill, v);
        result.lowLevel = a_in.level > 0 && a_in.level <= 8 && topSkill < 40.0f;

        // ---- scores ---------------------------------------------------------------------------
        std::vector<LineScore> scores;
        for (const auto& line : a_rules.lines) scores.push_back(Score(line, a_in, P));
        if (scores.empty()) return result;

        if (a_previous && !a_previous->line.empty()) {
            for (auto& s : scores) {
                if (s.line->id == a_previous->line || std::ranges::find(a_previous->composite, s.line->id) != a_previous->composite.end()) {
                    s.decision += P.hysteresis;   // damp flicker: the line she was just called keeps a small lead
                }
            }
        }
        const auto byDecision = [](const LineScore* a, const LineScore* b) { return a->decision > b->decision; };
        std::vector<const LineScore*> ranked;
        for (const auto& s : scores) ranked.push_back(&s);
        std::ranges::stable_sort(ranked, byDecision);
        for (std::size_t i = 0; i < ranked.size() && i < 3; ++i) {
            result.evidence.push_back({ ranked[i]->line->id, ranked[i]->score, ranked[i]->mainSkill, ranked[i]->mainPerks });
        }

        const auto bestOfSystem = [&](const std::string& a_system) -> const LineScore* {
            const LineScore* best = nullptr;
            for (const auto* s : ranked) {
                if (s->line->system == a_system) { best = s; break; }
            }
            return best;
        };
        const auto linesOf = [&](const std::string& a_system) {
            std::vector<const LineScore*> out;
            for (const auto* s : ranked) {
                if (s->line->system == a_system) out.push_back(s);
            }
            return out;
        };

        const auto finish = [&](const LineScore* a_line, std::string a_reason, float a_second) {
            result.system = a_line->line->system;
            result.line   = a_line->line->id;
            result.reason = std::move(a_reason);
            result.confidence = Confidence(a_line->score, a_second);

            // branch descent: the finest layer with enough, clearly dominant evidence
            std::vector<std::pair<std::string, int>> counts;
            int total = 0;
            for (const auto& branch : a_line->line->branches) {
                int n = 0;
                for (const auto& ref : branch.evidence) n += EvidenceCount(ref, a_in);
                counts.emplace_back(branch.id, n);
                total += n;
            }
            std::ranges::stable_sort(counts, [](const auto& a, const auto& b) { return a.second > b.second; });
            result.branches = counts;
            result.id   = a_line->line->id;
            result.path = { a_line->line->system, a_line->line->id };
            if (!counts.empty() && total > 0) {
                const int   best   = counts[0].second;
                const int   second = counts.size() > 1 ? counts[1].second : 0;
                const bool  enough = best >= P.branchMinEvidence;
                const bool  clear  = static_cast<float>(best) >= P.branchRatio * static_cast<float>(second);
                const bool  share  = static_cast<float>(best) >= P.branchShare * static_cast<float>(total);
                if (enough && clear && share) {
                    result.id = counts[0].first;
                    result.path.push_back(counts[0].first);
                } else if (result.reason == "dominant" || result.reason == "perkTieBreak" || result.reason == "specific") {
                    result.reason = "balancedUp";   // she has branch perks but no branch stands out: stay one layer up
                }
            }
        };

        // ---- one strong line in each of several systems (polymath) -----------------------------
        for (const auto& top : a_rules.tops) {
            if (top.systems.empty()) continue;
            std::vector<float> strongest;
            for (const auto& system : top.systems) {
                const auto* best = bestOfSystem(system);
                strongest.push_back(best ? best->score : 0.0f);
            }
            if (strongest.empty()) continue;
            const float lo = *std::ranges::min_element(strongest);
            const float hi = *std::ranges::max_element(strongest);
            if (lo >= top.minScore && hi - lo <= top.maxSpread) {
                result.id = top.id;
                result.path = { top.id };
                result.reason = "top";
                result.confidence = Confidence(lo, 0.0f);
                return result;
            }
        }

        // ---- support override: a craft far above every non-support skill ----------------------
        {
            std::vector<bool> supportSkill(kSkillCount, false);
            for (const auto& line : a_rules.lines) {
                if (!line.support) continue;
                for (const auto& [key, w] : line.skills) {
                    const int index = SkillIndexOf(key);
                    if (index >= 0) supportSkill[static_cast<std::size_t>(index)] = true;
                }
            }
            float other = 0.0f;
            for (int i = 0; i < kSkillCount; ++i) {
                if (!supportSkill[static_cast<std::size_t>(i)]) other = std::max(other, a_in.skill[static_cast<std::size_t>(i)]);
            }
            const LineScore* chosen = nullptr;
            float            chosenSkill = 0.0f;
            for (const auto* s : ranked) {
                if (!s->line->support || s->mainSkill < P.supportMin || s->mainSkill - other < P.supportLead) continue;
                if (!chosen || s->mainSkill > chosenSkill) { chosen = s; chosenSkill = s->mainSkill; }
            }
            if (chosen) {
                finish(chosen, "supportOverride", 0.0f);
                result.confidence = Clamp01((chosenSkill - other) / 40.0f);
                return result;
            }
        }

        // ---- pick the system ------------------------------------------------------------------
        std::vector<std::pair<std::string, const LineScore*>> systems;
        for (const auto& id : a_rules.systems) {
            if (const auto* best = bestOfSystem(id)) systems.emplace_back(id, best);
        }
        if (systems.empty()) return result;
        std::ranges::stable_sort(systems, [](const auto& a, const auto& b) { return a.second->decision > b.second->decision; });
        const auto* bestSystem = systems[0].second;
        if (bestSystem->score < P.enterSystem) return result;   // adventurer

        // two systems side by side: perks decide, otherwise she is a hybrid of both
        if (systems.size() > 1 && systems[1].second->score >= P.enterLine && bestSystem->score >= P.enterLine &&
            bestSystem->decision - systems[1].second->decision < P.margin) {
            const auto* a = bestSystem;
            const auto* b = systems[1].second;
            const float perkLead = a->perkNorm - b->perkNorm;
            if (Subsumes(*a->line, *b->line) || Subsumes(*b->line, *a->line)) {
                const auto* wide = Subsumes(*a->line, *b->line) ? a : b;
                finish(wide, "specific", (wide == a ? b : a)->score);
                return result;
            }
            if (std::fabs(perkLead) >= P.perkMargin) {
                const auto* winner = perkLead > 0 ? a : b;
                finish(winner, "perkTieBreak", (perkLead > 0 ? b : a)->score);
                return result;
            }
            const auto* hybrid = FindHybrid(a_rules, a->line->id, b->line->id);
            if (!hybrid) hybrid = FindHybrid(a_rules, systems[0].first, systems[1].first);
            if (hybrid) {
                result.id = hybrid->id;
                result.path = { hybrid->id };
                result.reason = "hybridNamed";
                result.system = a->line->system;
                result.line = a->line->id;
                result.composite = { a->line->id, b->line->id };
                result.confidence = Confidence(a->score, b->score);
                return result;
            }
            finish(a, "hybrid", b->score);   // no name for this pair: the stronger line, plus an honest "also trains"
            result.alsoTrains = b->line->id;
            return result;
        }

        // ---- inside the system ----------------------------------------------------------------
        const std::string systemId = systems[0].first;
        const auto        lines = linesOf(systemId);
        const auto*       first = lines[0];
        if (first->score < P.enterLine) {
            result.id = systemId;
            result.path = { systemId };
            result.system = systemId;
            result.line = first->line->id;
            result.reason = "systemOnly";
            result.confidence = Confidence(first->score, 0.0f);
            return result;
        }

        // every line of the system strong and level: the top title of that system
        for (const auto& top : a_rules.tops) {
            if (top.system != systemId) continue;
            std::vector<float> strong;
            for (const auto* s : lines) {
                if (s->score >= top.minScore) strong.push_back(s->score);
            }
            if (static_cast<int>(strong.size()) < top.minLines) continue;
            const float lo = *std::ranges::min_element(strong);
            const float hi = *std::ranges::max_element(strong);
            if (hi - lo <= top.maxSpread) {
                result.id = top.id;
                result.path = { systemId, top.id };
                result.system = systemId;
                result.line = first->line->id;
                result.reason = "top";
                result.confidence = Confidence(lo, 0.0f);
                return result;
            }
        }

        const LineScore* second = lines.size() > 1 ? lines[1] : nullptr;
        if (second && second->score >= P.enterLine && first->decision - second->decision < P.margin) {
            const float perkLead = first->perkNorm - second->perkNorm;
            if (Subsumes(*first->line, *second->line) || Subsumes(*second->line, *first->line)) {
                const auto* wide = Subsumes(*first->line, *second->line) ? first : second;
                finish(wide, "specific", (wide == first ? second : first)->score);
                return result;
            }
            if (std::fabs(perkLead) >= P.perkMargin) {
                const auto* winner = perkLead > 0 ? first : second;
                finish(winner, "perkTieBreak", (perkLead > 0 ? second : first)->score);
                return result;
            }
            const auto* hybrid = FindHybrid(a_rules, first->line->id, second->line->id);
            result.system = systemId;
            result.line = first->line->id;
            result.confidence = Confidence(first->score, second->score);
            if (hybrid) {
                result.id = hybrid->id;
                result.path = { systemId, hybrid->id };
                result.reason = "hybridNamed";
                result.composite = { first->line->id, second->line->id };
                return result;
            }
            // no named pair: compose a name in the order the rules list the lines (fixed, so it never flips)
            result.id = systemId + ".composite";
            result.path = { systemId, result.id };
            result.reason = "hybrid";
            result.composite = { first->line->id, second->line->id };
            if (LineOrder(a_rules, result.composite[0]) > LineOrder(a_rules, result.composite[1])) std::swap(result.composite[0], result.composite[1]);
            return result;
        }

        finish(first, "dominant", second ? second->score : 0.0f);
        return result;
    }
}

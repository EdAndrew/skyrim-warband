#include "data/ClassRules.h"

#include <algorithm>
#include <unordered_set>

#include <nlohmann/json.hpp>

namespace SW::Data
{
    namespace
    {
        using nlohmann::json;
        using namespace Domain;

        constexpr std::string_view kDefaultText =
#include "data/ClassRulesDefault.inc"
            ;

        std::vector<std::string> Strings(const json& a_node, const char* a_key)
        {
            std::vector<std::string> out;
            if (a_node.is_object() && a_node.contains(a_key) && a_node[a_key].is_array()) {
                for (const auto& v : a_node[a_key]) {
                    if (v.is_string() && !v.get<std::string>().empty()) out.push_back(v.get<std::string>());
                }
            }
            return out;
        }

        template <class T>
        void Read(const json& a_node, const char* a_key, T& a_out)
        {
            if (a_node.is_object() && a_node.contains(a_key) && a_node[a_key].is_number()) a_out = a_node[a_key].get<T>();
        }

        bool Fail(std::string* a_error, std::string a_message)
        {
            if (a_error) *a_error = std::move(a_message);
            return false;
        }
    }

    std::optional<ClassRules> ParseClassRules(std::string_view a_text, std::string* a_error)
    {
        const auto doc = json::parse(a_text.begin(), a_text.end(), nullptr, false, true);
        if (doc.is_discarded() || !doc.is_object()) {
            Fail(a_error, "not a JSON object");
            return std::nullopt;
        }

        ClassRules rules;
        if (doc.contains("params") && doc["params"].is_object()) {
            const auto& p = doc["params"];
            auto&       o = rules.params;
            Read(p, "minSkill", o.minSkill);
            Read(p, "enterSystem", o.enterSystem);
            Read(p, "enterLine", o.enterLine);
            Read(p, "margin", o.margin);
            Read(p, "perkMargin", o.perkMargin);
            Read(p, "perkSaturation", o.perkSaturation);
            Read(p, "weightSkill", o.weightSkill);
            Read(p, "weightPerk", o.weightPerk);
            Read(p, "branchMinEvidence", o.branchMinEvidence);
            Read(p, "branchRatio", o.branchRatio);
            Read(p, "branchShare", o.branchShare);
            Read(p, "supportMin", o.supportMin);
            Read(p, "supportLead", o.supportLead);
            Read(p, "hysteresis", o.hysteresis);
        }
        rules.systems = Strings(doc, "systems");

        std::unordered_set<std::string> ids;
        if (doc.contains("lines") && doc["lines"].is_array()) {
            for (const auto& node : doc["lines"]) {
                if (!node.is_object() || !node.contains("id") || !node["id"].is_string()) {
                    Fail(a_error, "a line without an id");
                    return std::nullopt;
                }
                ClassLine line;
                line.id      = node["id"].get<std::string>();
                line.system  = node.value("system", std::string{});
                line.support = node.value("support", false);
                if (!ids.insert(line.id).second) {
                    Fail(a_error, "duplicate line id " + line.id);
                    return std::nullopt;
                }
                if (std::ranges::find(rules.systems, line.system) == rules.systems.end()) {
                    Fail(a_error, "line " + line.id + " has an unknown system '" + line.system + "'");
                    return std::nullopt;
                }
                if (node.contains("skills") && node["skills"].is_object()) {
                    for (const auto& [key, weight] : node["skills"].items()) {
                        if (SkillIndexOf(key) < 0 || !weight.is_number() || weight.get<float>() <= 0.0f) {
                            Fail(a_error, "line " + line.id + " uses an unknown skill or weight: " + key);
                            return std::nullopt;
                        }
                        line.skills.emplace_back(key, weight.get<float>());
                    }
                }
                if (line.skills.empty()) {
                    Fail(a_error, "line " + line.id + " has no skills");
                    return std::nullopt;
                }
                if (node.contains("branches") && node["branches"].is_array()) {
                    for (const auto& b : node["branches"]) {
                        if (!b.is_object() || !b.contains("id") || !b["id"].is_string()) continue;
                        ClassBranch branch;
                        branch.id       = b["id"].get<std::string>();
                        branch.evidence = Strings(b, "evidence");
                        if (!branch.evidence.empty()) line.branches.push_back(std::move(branch));
                    }
                }
                rules.lines.push_back(std::move(line));
            }
        }
        if (rules.lines.empty()) {
            Fail(a_error, "no lines");
            return std::nullopt;
        }

        if (doc.contains("hybrids") && doc["hybrids"].is_array()) {
            for (const auto& h : doc["hybrids"]) {
                ClassHybrid hybrid;
                hybrid.of = Strings(h, "of");
                hybrid.id = h.is_object() ? h.value("id", std::string{}) : std::string{};
                if (hybrid.of.size() == 2 && !hybrid.id.empty()) rules.hybrids.push_back(std::move(hybrid));
            }
        }
        if (doc.contains("tops") && doc["tops"].is_array()) {
            for (const auto& t : doc["tops"]) {
                if (!t.is_object()) continue;
                ClassTop top;
                top.id      = t.value("id", std::string{});
                top.system  = t.value("system", std::string{});
                top.systems = Strings(t, "systems");
                Read(t, "minLines", top.minLines);
                Read(t, "minScore", top.minScore);
                Read(t, "maxSpread", top.maxSpread);
                if (!top.id.empty() && (!top.system.empty() || !top.systems.empty())) rules.tops.push_back(std::move(top));
            }
        }
        if (doc.contains("perkTags") && doc["perkTags"].is_array()) {
            for (const auto& t : doc["perkTags"]) {
                PerkTagRule rule;
                rule.tag       = t.is_object() ? t.value("tag", std::string{}) : std::string{};
                rule.editorIds = Strings(t, "editorId");
                rule.keywords  = Strings(t, "keywords");
                if (!rule.tag.empty()) rules.perkTags.push_back(std::move(rule));
            }
        }
        return rules;
    }

    const ClassRules& DefaultClassRules()
    {
        static const ClassRules rules = [] {
            std::string error;
            auto        parsed = ParseClassRules(kDefaultText, &error);
            return parsed ? std::move(*parsed) : ClassRules{};   // an empty rule set only ever means the built-in text is broken; a test guards it
        }();
        return rules;
    }
}

#include "data/Loader.h"

#include <format>
#include <fstream>

#include <nlohmann/json.hpp>

#include "domain/Names.h"

namespace SW::Data
{
    using namespace Domain;
    using nlohmann::json;

    namespace
    {
        struct Context
        {
            ValidationReport& report;
            std::string       file;
        };

        std::string Str(const json& a_obj, const char* a_key)
        {
            const auto it = a_obj.find(a_key);
            return it != a_obj.end() && it->is_string() ? it->get<std::string>() : std::string{};
        }

        int Int(const json& a_obj, const char* a_key, int a_default)
        {
            const auto it = a_obj.find(a_key);
            return it != a_obj.end() && it->is_number_integer() ? it->get<int>() : a_default;
        }

        bool Bool(const json& a_obj, const char* a_key, bool a_default)
        {
            const auto it = a_obj.find(a_key);
            return it != a_obj.end() && it->is_boolean() ? it->get<bool>() : a_default;
        }

        // V11: unknown enum value -> default + error.
        template <class E, std::size_t N>
        E Enum(const json& a_obj, const char* a_key, const Names::Table<E, N>& a_table, E a_default, Context& a_ctx, const std::string& a_where)
        {
            const auto text = Str(a_obj, a_key);
            if (text.empty()) {
                return a_default;
            }
            if (const auto value = Names::FromName(text, a_table)) {
                return *value;
            }
            a_ctx.report.Add(Severity::Error, "V11", a_where, std::format("unknown {} '{}', default used", a_key, text));
            return a_default;
        }

        const json* Array(const json* a_doc, const char* a_key, Context& a_ctx)
        {
            if (!a_doc) {
                a_ctx.report.Add(Severity::Error, "V01", a_ctx.file, "file missing or not valid JSON");
                return nullptr;
            }
            const auto it = a_doc->find(a_key);
            if (it == a_doc->end() || !it->is_array()) {
                a_ctx.report.Add(Severity::Error, "V01", a_ctx.file, std::format("'{}' array missing", a_key));
                return nullptr;
            }
            return &*it;
        }

        template <class Fn>
        void ForEachObject(const json* a_array, Context& a_ctx, Fn a_fn)
        {
            if (!a_array) {
                return;
            }
            std::size_t index = 0;
            for (const auto& item : *a_array) {
                if (item.is_object()) {
                    a_fn(item);
                } else {
                    a_ctx.report.Add(Severity::Error, "V01", std::format("{} [{}]", a_ctx.file, index), "entry is not an object, skipped");
                }
                ++index;
            }
        }
    }

    Roster Build(const Sources& a_sources, ValidationReport& a_report)
    {
        Roster roster;

        {
            Context ctx{ a_report, "rank/ladder.json" };
            ForEachObject(Array(a_sources.ladder, "ranks", ctx), ctx, [&](const json& o) {
                RankDef r;
                r.code = Str(o, "code");
                r.level = Int(o, "level", 0);
                r.category = Enum(o, "category", Names::kRankCategory, RankCategory::Enlisted, ctx, "rank " + r.code);
                roster.ladder.push_back(std::move(r));
            });
        }
        {
            Context ctx{ a_report, "members.json" };
            ForEachObject(Array(a_sources.members, "members", ctx), ctx, [&](const json& o) {
                Member m;
                m.id = Str(o, "id");
                const auto where = "member " + m.id;
                m.name = Str(o, "name");
                m.title = Str(o, "title");
                m.bio = Str(o, "bio");
                m.notes = Str(o, "notes");
                m.joined = Str(o, "joined");
                m.identityFaction = Str(o, "identityFaction");
                m.isPlayer = Bool(o, "isPlayer", false);
                m.status = Enum(o, "status", Names::kMemberStatus, MemberStatus::Active, ctx, where);
                m.track = Enum(o, "track", Names::kTrack, Track::Smart, ctx, where);
                if (const auto it = o.find("nexusId"); it != o.end() && it->is_number_unsigned()) {
                    m.nexusId = it->get<std::uint32_t>();
                }
                if (const auto it = o.find("forms"); it != o.end() && it->is_array()) {
                    for (const auto& text : *it) {
                        const auto ref = text.is_string() ? FormRef::Parse(text.get<std::string>()) : std::nullopt;
                        if (ref) {
                            m.forms.push_back(*ref);
                        } else {
                            a_report.Add(Severity::Error, "V05", where, "invalid form reference " + text.dump());
                        }
                    }
                }
                roster.members.push_back(std::move(m));
            });
        }
        {
            Context ctx{ a_report, "units.json" };
            ForEachObject(Array(a_sources.units, "units", ctx), ctx, [&](const json& o) {
                Unit u;
                u.id = Str(o, "id");
                u.name = Str(o, "name");
                u.parent = Str(o, "parent");
                u.location = Str(o, "location");
                u.order = Int(o, "order", 0);
                u.kind = Enum(o, "kind", Names::kUnitKind, UnitKind::Department, ctx, "unit " + u.id);
                roster.units.push_back(std::move(u));
            });
        }
        {
            Context ctx{ a_report, "posts.json" };
            ForEachObject(Array(a_sources.posts, "posts", ctx), ctx, [&](const json& o) {
                Post p;
                p.id = Str(o, "id");
                const auto where = "post " + p.id;
                p.unit = Str(o, "unit");
                p.name = Str(o, "name");
                p.grade = Enum(o, "grade", Names::kPostGrade, PostGrade::Soldier, ctx, where);
                p.role = Enum(o, "role", Names::kRole, Role::Other, ctx, where);
                p.slots = Int(o, "slots", 1);
                p.chief = Bool(o, "chief", false);
                p.auxiliary = Bool(o, "auxiliary", false);
                p.order = Int(o, "order", 0);
                if (const auto it = o.find("rankRange"); it != o.end()) {
                    if (it->is_array() && it->size() == 2 && (*it)[0].is_string() && (*it)[1].is_string()) {
                        p.range.minCode = (*it)[0].get<std::string>();
                        p.range.maxCode = (*it)[1].get<std::string>();
                    } else {
                        a_report.Add(Severity::Error, "V08", where, "rankRange must be [\"Rmin\", \"Rmax\"]");
                    }
                }
                roster.posts.push_back(std::move(p));
            });
        }
        {
            Context ctx{ a_report, "assignments.json" };
            ForEachObject(Array(a_sources.assignments, "assignments", ctx), ctx, [&](const json& o) {
                Assignment a;
                a.member = Str(o, "member");
                a.post = Str(o, "post");
                a.since = Str(o, "since");
                a.mode = Enum(o, "mode", Names::kAssignmentMode, AssignmentMode::Formal, ctx, std::format("assignment {} -> {}", a.member, a.post));
                a.primary = Bool(o, "primary", a.mode != AssignmentMode::Concurrent);
                roster.assignments.push_back(std::move(a));
            });
        }
        {
            Context ctx{ a_report, "rank_grants.json" };
            ForEachObject(Array(a_sources.grants, "grants", ctx), ctx, [&](const json& o) {
                RankGrant g;
                g.member = Str(o, "member");
                g.rank = Str(o, "rank");
                g.since = Str(o, "since");
                g.type = Enum(o, "type", Names::kRankType, RankType::Regular, ctx, "grant " + g.member);
                roster.grants.push_back(std::move(g));
            });
        }

        Validate(roster, a_report);
        return roster;
    }

    PromotionRules LoadPromotionRules(const std::filesystem::path& a_dataDir, ValidationReport& a_report)
    {
        PromotionRules rules;
        std::ifstream  file(a_dataDir / "rank" / "promotion.json", std::ios::binary);
        if (!file) {
            a_report.Add(Severity::Warning, "V01", "rank/promotion.json", "missing, no minimum days in rank");
            return rules;
        }
        const json doc = json::parse(file, nullptr, false, true);
        if (doc.is_discarded() || !doc.is_object()) {
            a_report.Add(Severity::Error, "V01", "rank/promotion.json", "JSON syntax error");
            return rules;
        }
        if (const auto it = doc.find("minDaysInRank"); it != doc.end() && it->is_object()) {
            for (const auto& [code, days] : it->items()) {
                if (days.is_number_integer()) {
                    rules.minDaysInRank[code] = days.get<int>();
                }
            }
        }
        rules.maxByCommand = Str(doc, "maxByCommand").empty() ? rules.maxByCommand : Str(doc, "maxByCommand");
        return rules;
    }

    Roster LoadPreset(const std::filesystem::path& a_dataDir, std::string_view a_preset, ValidationReport& a_report)
    {
        const auto read = [&](const std::filesystem::path& a_path) -> std::optional<json> {
            std::ifstream file(a_path, std::ios::binary);
            if (!file) {
                return std::nullopt;
            }
            try {
                return json::parse(file, nullptr, true, true);
            } catch (const std::exception& e) {
                a_report.Add(Severity::Error, "V01", a_path.filename().string(), std::string("JSON syntax error: ") + e.what());
                return json();  // present but invalid
            }
        };

        const auto preset = a_dataDir / "presets" / std::string(a_preset);
        auto ladder = read(a_dataDir / "rank" / "ladder.json");
        auto members = read(preset / "members.json");
        auto units = read(preset / "units.json");
        auto posts = read(preset / "posts.json");
        auto assignments = read(preset / "assignments.json");
        auto grants = read(preset / "rank_grants.json");

        const auto ptr = [](std::optional<json>& a_doc) { return a_doc && a_doc->is_object() ? &*a_doc : nullptr; };
        return Build({ ptr(ladder), ptr(members), ptr(units), ptr(posts), ptr(assignments), ptr(grants) }, a_report);
    }
}
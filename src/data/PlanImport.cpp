#include "data/PlanImport.h"

#include <algorithm>
#include <fstream>
#include <unordered_set>

#include <nlohmann/json.hpp>

#include "domain/Names.h"
#include "domain/RankSystem.h"

namespace SW::Data
{
    using namespace Domain;
    using nlohmann::json;

    namespace
    {
        struct Texts
        {
            std::string en;
            std::string zh;
        };

        // "text" or { "en": "...", "zh": "..." }
        std::optional<Texts> TextOf(const json& a_obj, const char* a_key)
        {
            const auto it = a_obj.find(a_key);
            if (it == a_obj.end()) {
                return std::nullopt;
            }
            if (it->is_string()) {
                return Texts{ it->get<std::string>(), {} };
            }
            if (it->is_object()) {
                Texts t;
                if (const auto en = it->find("en"); en != it->end() && en->is_string()) t.en = en->get<std::string>();
                if (const auto zh = it->find("zh"); zh != it->end() && zh->is_string()) t.zh = zh->get<std::string>();
                return t;
            }
            return std::nullopt;
        }

        std::optional<std::string> StrOf(const json& a_obj, const char* a_key)
        {
            const auto it = a_obj.find(a_key);
            return it != a_obj.end() && it->is_string() ? std::optional<std::string>(it->get<std::string>()) : std::nullopt;
        }

        std::string Str(const json& a_obj, const char* a_key) { return StrOf(a_obj, a_key).value_or(std::string{}); }

        std::optional<int> IntOf(const json& a_obj, const char* a_key)
        {
            const auto it = a_obj.find(a_key);
            return it != a_obj.end() && it->is_number_integer() ? std::optional<int>(it->get<int>()) : std::nullopt;
        }

        std::optional<bool> BoolOf(const json& a_obj, const char* a_key)
        {
            const auto it = a_obj.find(a_key);
            return it != a_obj.end() && it->is_boolean() ? std::optional<bool>(it->get<bool>()) : std::nullopt;
        }

        template <class E, std::size_t N>
        std::optional<E> EnumOf(const json& a_obj, const char* a_key, const Names::Table<E, N>& a_table, ValidationReport& a_report, const std::string& a_where)
        {
            const auto text = StrOf(a_obj, a_key);
            if (!text || text->empty()) {
                return std::nullopt;
            }
            if (auto value = Names::FromName(*text, a_table)) {
                return value;
            }
            a_report.Add(Severity::Warning, "P03", a_where, "unknown " + std::string(a_key) + " '" + *text + "', ignored");
            return std::nullopt;
        }

        std::vector<std::string> Strings(const json& a_obj, const char* a_key)
        {
            std::vector<std::string> out;
            if (const auto it = a_obj.find(a_key); it != a_obj.end() && it->is_array()) {
                for (const auto& s : *it) {
                    if (s.is_string()) out.push_back(s.get<std::string>());
                }
            }
            return out;
        }

        const json* ArrayOf(const json& a_obj, const char* a_key)
        {
            const auto it = a_obj.find(a_key);
            return it != a_obj.end() && it->is_array() ? &*it : nullptr;
        }

        void ParseStructure(const json& a_structure, Plan& a_plan, ValidationReport& a_report)
        {
            a_plan.hasStructure = true;
            a_plan.baseGeneric = Str(a_structure, "base") == "generic";
            a_plan.removeUnits = Strings(a_structure, "removeUnits");
            a_plan.removePosts = Strings(a_structure, "removePosts");
            if (const auto* units = ArrayOf(a_structure, "units")) {
                for (const auto& o : *units) {
                    if (!o.is_object() || Str(o, "id").empty()) {
                        a_report.Add(Severity::Warning, "P04", "structure.units", "unit without id, skipped");
                        continue;
                    }
                    PlanUnit u;
                    u.id = Str(o, "id");
                    const auto where = "unit " + u.id;
                    if (const auto name = TextOf(o, "name")) {
                        if (!name->en.empty()) u.name = name->en;
                        if (!name->zh.empty()) u.nameZh = name->zh;
                    }
                    u.parent = StrOf(o, "parent");
                    u.location = StrOf(o, "location");
                    u.kind = EnumOf(o, "kind", Names::kUnitKind, a_report, where);
                    u.order = IntOf(o, "order");
                    a_plan.units.push_back(std::move(u));
                }
            }
            if (const auto* posts = ArrayOf(a_structure, "posts")) {
                for (const auto& o : *posts) {
                    if (!o.is_object() || Str(o, "id").empty()) {
                        a_report.Add(Severity::Warning, "P04", "structure.posts", "post without id, skipped");
                        continue;
                    }
                    PlanPost p;
                    p.id = Str(o, "id");
                    const auto where = "post " + p.id;
                    if (const auto name = TextOf(o, "name")) {
                        if (!name->en.empty()) p.name = name->en;
                        if (!name->zh.empty()) p.nameZh = name->zh;
                    }
                    p.unit = StrOf(o, "unit");
                    p.type = StrOf(o, "type");
                    p.grade = EnumOf(o, "grade", Names::kPostGrade, a_report, where);
                    p.role = EnumOf(o, "role", Names::kRole, a_report, where);
                    p.slots = IntOf(o, "slots");
                    p.order = IntOf(o, "order");
                    p.chief = BoolOf(o, "chief");
                    p.auxiliary = BoolOf(o, "auxiliary");
                    a_plan.posts.push_back(std::move(p));
                }
            }
        }
    }

    std::vector<PlanMember> ParseMembers(const json& a_array, ValidationReport& a_report)
    {
        std::vector<PlanMember>         out;
        std::unordered_set<std::string> ids;
        if (!a_array.is_array()) {
            return out;
        }
        for (const auto& o : a_array) {
            if (!o.is_object() || Str(o, "id").empty()) {
                a_report.Add(Severity::Warning, "P04", "staffing.members", "member without id, skipped");
                continue;
            }
            PlanMember pm;
            auto&      m = pm.member;
            m.id = Str(o, "id");
            const auto where = "member " + m.id;
            if (!ids.insert(m.id).second) {
                a_report.Add(Severity::Error, "P02", where, "duplicate member id, later entry dropped");
                continue;
            }
            const auto name = TextOf(o, "name").value_or(Texts{});
            m.name = name.en.empty() ? m.id : name.en;
            m.nameZh = name.zh;
            const auto title = TextOf(o, "title").value_or(Texts{});
            m.title = title.en;
            m.titleZh = title.zh;
            const auto bio = TextOf(o, "bio").value_or(Texts{});
            m.bio = bio.en;
            m.bioZh = bio.zh;
            m.notes = TextOf(o, "notes").value_or(Texts{}).en;
            m.plannedPost = Str(o, "plannedPost");
            m.identityFaction = StrOf(o, "identity").value_or(Str(o, "identityFaction"));
            m.status = MemberStatus::NotJoined;
            if (const auto track = EnumOf(o, "track", Names::kTrack, a_report, where)) {
                m.track = *track;
            }
            if (const auto it = o.find("nexusId"); it != o.end() && it->is_number_unsigned()) {
                m.nexusId = it->get<std::uint32_t>();
            }
            if (const auto* forms = ArrayOf(o, "forms")) {
                for (const auto& text : *forms) {
                    const auto ref = text.is_string() ? FormRef::Parse(text.get<std::string>()) : std::nullopt;
                    if (ref) {
                        m.forms.push_back(*ref);
                    } else {
                        a_report.Add(Severity::Warning, "P05", where, "invalid form reference " + text.dump());
                    }
                }
            }
            pm.rank = Str(o, "rank");
            out.push_back(std::move(pm));
        }
        return out;
    }

    std::optional<Plan> ParsePlan(const json& a_doc, ValidationReport& a_report)
    {
        if (!a_doc.is_object() || Str(a_doc, "format") != kPlanFormat) {
            a_report.Add(Severity::Error, "P01", "plan", "not a warband plan (format must be 'skyrim-warband-plan')");
            return std::nullopt;
        }
        const int version = IntOf(a_doc, "version").value_or(0);
        if (version < 1 || version > kPlanVersion) {
            a_report.Add(Severity::Error, "P01", "plan", "unsupported plan version " + std::to_string(version));
            return std::nullopt;
        }
        Plan plan;
        plan.id = Str(a_doc, "id");
        const auto name = TextOf(a_doc, "name").value_or(Texts{});
        plan.name = name.en.empty() ? plan.id : name.en;
        plan.nameZh = name.zh;
        const auto description = TextOf(a_doc, "description").value_or(Texts{});
        plan.description = description.en;
        plan.descriptionZh = description.zh;
        if (const auto it = a_doc.find("structure"); it != a_doc.end() && it->is_object()) {
            ParseStructure(*it, plan, a_report);
        }
        if (const auto it = a_doc.find("staffing"); it != a_doc.end() && it->is_object()) {
            plan.hasStaffing = true;
            if (const auto* members = ArrayOf(*it, "members")) {
                plan.members = ParseMembers(*members, a_report);
                if (version < 2) {
                    // v0.31: a v1 plan carries 13-rank codes; convert them to the nine-rank ladder.
                    for (auto& m : plan.members) {
                        if (const auto to = RankSystem::LoreRank(m.rank); !to.empty()) m.rank = std::string(to);
                    }
                    a_report.Add(Severity::Info, "P06", "plan", "v1 plan: ranks converted to the nine-rank ladder");
                }
            }
        }
        return plan;
    }

    std::optional<Plan> ReadPlan(const std::filesystem::path& a_file, ValidationReport& a_report)
    {
        std::ifstream file(a_file, std::ios::binary);
        if (!file) {
            a_report.Add(Severity::Error, "P01", a_file.filename().string(), "file cannot be opened");
            return std::nullopt;
        }
        const auto doc = json::parse(file, nullptr, false, true);
        if (doc.is_discarded()) {
            a_report.Add(Severity::Error, "P01", a_file.filename().string(), "not valid JSON");
            return std::nullopt;
        }
        return ParsePlan(doc, a_report);
    }

    std::vector<PlanFile> ListPlans(const std::filesystem::path& a_dir)
    {
        std::vector<PlanFile> out;
        std::error_code       ec;
        if (!std::filesystem::is_directory(a_dir, ec)) {
            return out;
        }
        for (const auto& entry : std::filesystem::directory_iterator(a_dir, ec)) {
            if (!entry.is_regular_file(ec) || entry.path().extension() != ".json") {
                continue;
            }
            PlanFile f;
            f.path = entry.path();
            f.plan = ReadPlan(f.path, f.report);
            out.push_back(std::move(f));
        }
        std::ranges::sort(out, {}, [](const PlanFile& f) { return f.path.filename().string(); });
        return out;
    }

    std::vector<PlanMember> LoadLegacyMembers(const std::filesystem::path& a_file, ValidationReport& a_report)
    {
        std::ifstream file(a_file, std::ios::binary);
        if (!file) {
            a_report.Add(Severity::Warning, "P01", a_file.filename().string(), "legacy member file missing");
            return {};
        }
        const auto doc = json::parse(file, nullptr, false, true);
        if (doc.is_discarded() || !doc.is_object() || !doc.contains("members")) {
            a_report.Add(Severity::Error, "P01", a_file.filename().string(), "legacy member file is not valid");
            return {};
        }
        return ParseMembers(doc["members"], a_report);
    }
}

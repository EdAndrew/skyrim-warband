#include "data/StateCodec.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <nlohmann/json.hpp>

#include "domain/Names.h"
#include "domain/RankSystem.h"
#include "domain/Stations.h"

namespace SW::Data
{
    using namespace Domain;
    using nlohmann::json;

    namespace
    {
        // ------------------------------------------------------------ encode
        json Date(const GameDate& a)
        {
            return json::array({ a.days, a.year, a.month, a.day });
        }

        // Ordered [key, value] pairs: a JSON object would re-sort the keys.
        json Args(const std::vector<std::pair<std::string, std::string>>& a_args)
        {
            json a = json::array();
            for (const auto& [k, v] : a_args) {
                a.push_back(json::array({ k, v }));
            }
            return a;
        }

        json EncodeMember(const Member& m)
        {
            json forms = json::array();
            for (const auto& f : m.forms) {
                forms.push_back(f.ToString());
            }
            json o{ { "id", m.id }, { "name", m.name }, { "forms", forms }, { "status", Names::ToName(m.status) }, { "track", Names::ToName(m.track) } };
            if (!m.title.empty()) o["title"] = m.title;
            if (!m.bio.empty()) o["bio"] = m.bio;
            if (!m.notes.empty()) o["notes"] = m.notes;
            if (!m.nameZh.empty()) o["nameZh"] = m.nameZh;
            if (!m.titleZh.empty()) o["titleZh"] = m.titleZh;
            if (!m.bioZh.empty()) o["bioZh"] = m.bioZh;
            if (!m.plannedPost.empty()) o["plannedPost"] = m.plannedPost;
            if (!m.identityFaction.empty()) o["identityFaction"] = m.identityFaction;
            if (m.nexusId) o["nexusId"] = *m.nexusId;
            return o;
        }

        json EncodeUnit(const Unit& u)
        {
            json o{ { "id", u.id }, { "name", u.name }, { "parent", u.parent }, { "kind", Names::ToName(u.kind) }, { "order", u.order } };
            if (!u.nameZh.empty()) o["nameZh"] = u.nameZh;
            if (!u.location.empty()) o["location"] = u.location;
            return o;
        }

        json EncodePost(const Post& p)
        {
            json o{ { "id", p.id }, { "unit", p.unit }, { "name", p.name }, { "num", p.num }, { "grade", Names::ToName(p.grade) }, { "role", Names::ToName(p.role) },
                { "slots", p.slots }, { "order", p.order } };
            if (!p.nameZh.empty()) o["nameZh"] = p.nameZh;
            if (!p.type.empty()) o["type"] = p.type;
            if (p.chief) o["chief"] = true;
            if (p.auxiliary) o["auxiliary"] = true;
            return o;
        }

        // ------------------------------------------------------------ decode helpers (lenient: bad fields keep defaults)
        GameDate ReadDate(const json& a)
        {
            GameDate d;
            if (a.is_array() && a.size() == 4) {
                d.days = a[0].is_number() ? a[0].get<float>() : 0.0f;
                d.year = a[1].is_number_integer() ? a[1].get<int>() : 0;
                d.month = a[2].is_number_integer() ? a[2].get<int>() : 0;
                d.day = a[3].is_number_integer() ? a[3].get<int>() : 0;
            }
            return d;
        }

        std::string Str(const json& o, const char* k) { return o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string{}; }
        float       Num(const json& o, const char* k, float d) { return o.contains(k) && o[k].is_number() ? o[k].get<float>() : d; }
        int         Int(const json& o, const char* k, int d) { return o.contains(k) && o[k].is_number_integer() ? o[k].get<int>() : d; }
        bool        Bool(const json& o, const char* k, bool d) { return o.contains(k) && o[k].is_boolean() ? o[k].get<bool>() : d; }

        template <class E, std::size_t N>
        E Enum(const json& o, const char* k, const Names::Table<E, N>& t, E d, ValidationReport& r)
        {
            const auto text = Str(o, k);
            if (text.empty()) {
                return d;
            }
            if (auto v = Names::FromName(text, t)) {
                return *v;
            }
            r.Add(Severity::Warning, "C04", k, "unknown value '" + text + "', default used");
            return d;
        }

        const json& Array(const json& o, const char* k)
        {
            static const json empty = json::array();
            return o.contains(k) && o[k].is_array() ? o[k] : empty;
        }

        // ------------------------------------------------------------ v0.31: 13 -> 9 rank codes
        // Touches grants, rank history and the rank arguments of orders. Dates and members are untouched.
        int MigrateLoreRanks(json& a_doc)
        {
            int changed = 0;
            const auto remap = [&](json& o, const char* a_key) {
                if (!o.is_object()) return;
                auto it = o.find(a_key);
                if (it == o.end() || !it->is_string()) return;
                const auto to = RankSystem::LoreRank(it->get<std::string>());
                if (!to.empty()) { *it = std::string(to); ++changed; }
            };
            const auto each = [&](const char* a_array, auto&& a_fn) {
                if (a_doc.contains(a_array) && a_doc[a_array].is_array()) {
                    for (auto& o : a_doc[a_array]) a_fn(o);
                }
            };
            each("grants", [&](json& o) { remap(o, "rank"); });
            each("rankHistory", [&](json& o) { remap(o, "from"); remap(o, "to"); });
            each("orders", [&](json& o) {
                if (!o.contains("args") || !o["args"].is_array()) return;
                for (auto& pair : o["args"]) {
                    if (!pair.is_array() || pair.size() != 2 || !pair[0].is_string() || !pair[1].is_string()) continue;
                    const auto key = pair[0].get<std::string>();
                    if (key != "rank" && key != "fromRank" && key != "toRank") continue;
                    const auto to = RankSystem::LoreRank(pair[1].get<std::string>());
                    if (!to.empty()) { pair[1] = std::string(to); ++changed; }
                }
            });
            return changed;
        }

        // ------------------------------------------------------------ migrations: v(n) -> v(n+1) on the raw JSON
        bool Migrate(json& a_doc, ValidationReport& a_report)
        {
            int version = a_doc.value("schema", 0);
            if (version < 1) {
                a_report.Add(Severity::Error, "C05", "co-save", "no migration from schema " + std::to_string(version));
                return false;
            }
            if (version == 1) {
                // 1 -> 2: one post per member. Keep each member's primary post, drop concurrent posts;
                // appointment modes and rank types are no longer stored (ignored on read).
                if (a_doc.contains("assignments") && a_doc["assignments"].is_array()) {
                    json kept = json::array();
                    for (const auto& a : a_doc["assignments"]) {
                        const bool primary = a.contains("primary") && a["primary"].is_boolean() ? a["primary"].get<bool>() : a.value("mode", "") != "concurrent";
                        if (primary) {
                            kept.push_back(a);
                        }
                    }
                    a_report.Add(Severity::Info, "C06", "co-save", std::format("migrated from schema 1: {} concurrent post(s) dropped", a_doc["assignments"].size() - kept.size()));
                    a_doc["assignments"] = std::move(kept);
                }
                version = 2;
            }
            if (version < 4) {
                const int changed = MigrateLoreRanks(a_doc);
                a_report.Add(Severity::Info, "C09", "co-save", std::format("ranks remapped to the nine-rank ladder ({} code(s))", changed));
                if (version == 3) version = 4;   // 1 / 2 stay: the structure migration is decided from schema < 3
            }
            a_doc["schema"] = version;
            return true;
        }
    }

    std::string Encode(const WarbandState& s)
    {
        json doc;
        doc["schema"] = WarbandState::kSchemaVersion;
        doc["preset"] = { { "id", s.presetId }, { "version", s.presetVersion } };
        doc["nextOrder"] = s.nextOrder;

        json units = json::array();
        for (const auto& u : s.units) units.push_back(EncodeUnit(u));
        doc["units"] = units;
        json posts = json::array();
        for (const auto& p : s.posts) posts.push_back(EncodePost(p));
        doc["posts"] = posts;

        json extra = json::array();
        for (const auto& m : s.extraMembers) extra.push_back(EncodeMember(m));
        doc["extraMembers"] = extra;

        json members = json::array();
        for (const auto& m : s.members) {
            json o{ { "id", m.id }, { "status", Names::ToName(m.status) } };
            if (m.joined) o["joined"] = Date(*m.joined);
            if (m.left) o["left"] = Date(*m.left);
            members.push_back(o);
        }
        doc["members"] = members;

        json assignments = json::array();
        for (const auto& a : s.assignments) {
            json o{ { "member", a.member }, { "post", a.post }, { "sinceDays", a.sinceDays } };
            if (!a.since.empty()) o["since"] = a.since;
            assignments.push_back(o);
        }
        doc["assignments"] = assignments;

        json grants = json::array();
        for (const auto& g : s.grants) {
            json o{ { "member", g.member }, { "rank", g.rank }, { "sinceDays", g.sinceDays } };
            if (!g.since.empty()) o["since"] = g.since;
            grants.push_back(o);
        }
        doc["grants"] = grants;

        json orders = json::array();
        for (const auto& o : s.orders) {
            orders.push_back({ { "n", o.number }, { "date", Date(o.date) }, { "kind", Names::ToName(o.kind) }, { "args", Args(o.args) }, { "status", Names::ToName(o.status) } });
        }
        doc["orders"] = orders;

        json postHistory = json::array();
        for (const auto& p : s.postHistory) {
            postHistory.push_back({ { "order", p.order }, { "date", Date(p.date) }, { "member", p.member }, { "post", p.post }, { "change", Names::ToName(p.change) } });
        }
        doc["postHistory"] = postHistory;

        json rankHistory = json::array();
        for (const auto& r : s.rankHistory) {
            rankHistory.push_back({ { "order", r.order }, { "date", Date(r.date) }, { "member", r.member }, { "from", r.from }, { "to", r.to }, { "change", Names::ToName(r.change) } });
        }
        doc["rankHistory"] = rankHistory;

        // v0.25 stations
        json stations = json::array();
        for (const auto& st : s.stations) {
            stations.push_back({ { "id", st.id }, { "name", st.name }, { "marker", st.markerFormId }, { "location", st.location }, { "cell", st.cell },
                { "pos", json::array({ st.x, st.y, st.z }) } });
        }
        doc["stations"] = stations;
        doc["unitStations"] = Args(s.unitStations);
        doc["memberStations"] = Args(s.memberStations);
        doc["parkingMarker"] = s.parkingMarker;
        doc["nextStation"] = s.nextStation;

        // 0.3.2 intel history (optional: old readers ignore unknown keys, no schema bump)
        json intel = json::object();
        json recent = json::array();
        for (const auto& id : s.intelHistory.recent) recent.push_back(id);
        intel["recent"] = recent;
        json lastDays = json::array();
        for (const auto& [id, day] : s.intelHistory.lastDays) lastDays.push_back(json::array({ id, day }));
        intel["lastDays"] = lastDays;
        json recentTopics = json::array();
        for (const int topic : s.intelHistory.recentTopics) recentTopics.push_back(topic);
        intel["recentTopics"] = recentTopics;
        intel["lastBriefing"] = s.intelHistory.lastBriefing;
        intel["briefings"] = s.intelHistory.briefings;
        doc["intelHistory"] = intel;
        return doc.dump();
    }

    DecodeResult Decode(const std::string& a_text, WarbandState& a_state, ValidationReport& a_report, const MigrationSources& a_sources)
    {
        if (a_text.empty()) {
            return DecodeResult::Empty;
        }
        json doc = json::parse(a_text, nullptr, false);
        if (doc.is_discarded() || !doc.is_object()) {
            a_report.Add(Severity::Error, "C01", "co-save", "record is not valid JSON");
            return DecodeResult::BadJson;
        }
        const int  schema = doc.value("schema", 0);
        const bool loreMigrated = schema < 4;   // this load remaps a 13-rank save
        if (schema > WarbandState::kSchemaVersion) {
            a_report.Add(Severity::Error, "C02", "co-save", "made by a newer version (schema " + std::to_string(schema) + ")");
            return DecodeResult::TooNew;
        }
        if (!Migrate(doc, a_report)) {
            return DecodeResult::Invalid;
        }
        const bool structureMissing = doc.value("schema", 0) < 3;   // schema 2: the structure was not in the save yet

        WarbandState s;
        try {
            if (doc.contains("preset") && doc["preset"].is_object()) {
                s.presetId = Str(doc["preset"], "id");
                s.presetVersion = Str(doc["preset"], "version");
            }
            s.nextOrder = Int(doc, "nextOrder", 1);
            for (const auto& o : Array(doc, "extraMembers")) {
                Member m;
                m.id = Str(o, "id");
                m.name = Str(o, "name");
                m.title = Str(o, "title");
                m.bio = Str(o, "bio");
                m.notes = Str(o, "notes");
                m.nameZh = Str(o, "nameZh");
                m.titleZh = Str(o, "titleZh");
                m.bioZh = Str(o, "bioZh");
                m.plannedPost = Str(o, "plannedPost");
                m.identityFaction = Str(o, "identityFaction");
                m.status = Enum(o, "status", Names::kMemberStatus, MemberStatus::Active, a_report);
                m.track = Enum(o, "track", Names::kTrack, Track::Smart, a_report);
                if (o.contains("nexusId") && o["nexusId"].is_number_unsigned()) m.nexusId = o["nexusId"].get<std::uint32_t>();
                for (const auto& f : Array(o, "forms")) {
                    if (auto ref = f.is_string() ? FormRef::Parse(f.get<std::string>()) : std::nullopt) m.forms.push_back(*ref);
                }
                if (!m.id.empty()) s.extraMembers.push_back(std::move(m));
            }
            for (const auto& o : Array(doc, "units")) {
                Unit u;
                u.id = Str(o, "id");
                u.name = Str(o, "name");
                u.nameZh = Str(o, "nameZh");
                u.parent = Str(o, "parent");
                u.location = Str(o, "location");
                u.kind = Enum(o, "kind", Names::kUnitKind, UnitKind::Department, a_report);
                u.order = Int(o, "order", 0);
                if (!u.id.empty()) s.units.push_back(std::move(u));
            }
            for (const auto& o : Array(doc, "posts")) {
                Post p;
                p.id = Str(o, "id");
                p.unit = Str(o, "unit");
                p.name = Str(o, "name");
                p.nameZh = Str(o, "nameZh");
                p.type = Str(o, "type");
                p.num = Int(o, "num", 0);
                p.grade = Enum(o, "grade", Names::kPostGrade, PostGrade::Soldier, a_report);
                p.role = Enum(o, "role", Names::kRole, Role::Other, a_report);
                p.slots = Int(o, "slots", 1);
                p.order = Int(o, "order", 0);
                p.chief = Bool(o, "chief", false);
                p.auxiliary = Bool(o, "auxiliary", false);
                if (!p.id.empty()) s.posts.push_back(std::move(p));
            }
            for (const auto& o : Array(doc, "members")) {
                MemberState m;
                m.id = Str(o, "id");
                m.status = Enum(o, "status", Names::kMemberStatus, MemberStatus::Active, a_report);
                if (o.contains("joined")) m.joined = ReadDate(o["joined"]);
                if (o.contains("left")) m.left = ReadDate(o["left"]);
                if (!m.id.empty()) s.members.push_back(std::move(m));
            }
            for (const auto& o : Array(doc, "assignments")) {
                Assignment a;
                a.member = Str(o, "member");
                a.post = Str(o, "post");
                a.since = Str(o, "since");
                a.sinceDays = Num(o, "sinceDays", -1.0f);
                s.assignments.push_back(std::move(a));
            }
            for (const auto& o : Array(doc, "grants")) {
                RankGrant g;
                g.member = Str(o, "member");
                g.rank = Str(o, "rank");
                g.since = Str(o, "since");
                g.sinceDays = Num(o, "sinceDays", -1.0f);
                s.grants.push_back(std::move(g));
            }
            for (const auto& o : Array(doc, "orders")) {
                Order order;
                order.number = Int(o, "n", 0);
                order.date = ReadDate(o.value("date", json::array()));
                order.kind = Enum(o, "kind", Names::kOrderKind, OrderKind::Custom, a_report);
                order.status = Enum(o, "status", Names::kOrderStatus, OrderStatus::InForce, a_report);
                for (const auto& pair : Array(o, "args")) {
                    if (pair.is_array() && pair.size() == 2 && pair[0].is_string()) {
                        order.args.emplace_back(pair[0].get<std::string>(), pair[1].is_string() ? pair[1].get<std::string>() : pair[1].dump());
                    }
                }
                s.orders.push_back(std::move(order));
            }
            for (const auto& o : Array(doc, "postHistory")) {
                PostRecord p;
                p.order = Int(o, "order", 0);
                p.date = ReadDate(o.value("date", json::array()));
                p.member = Str(o, "member");
                p.post = Str(o, "post");
                p.change = Enum(o, "change", Names::kChangeKind, ChangeKind::Initial, a_report);
                s.postHistory.push_back(std::move(p));
            }
            for (const auto& o : Array(doc, "rankHistory")) {
                RankRecord r;
                r.order = Int(o, "order", 0);
                r.date = ReadDate(o.value("date", json::array()));
                r.member = Str(o, "member");
                r.from = Str(o, "from");
                r.to = Str(o, "to");
                r.change = Enum(o, "change", Names::kChangeKind, ChangeKind::Initial, a_report);
                s.rankHistory.push_back(std::move(r));
            }
            // v0.25 stations: absent in older co-saves (= empty); bad entries are skipped
            for (const auto& o : Array(doc, "stations")) {
                Station st;
                st.id = Str(o, "id");
                st.name = Str(o, "name");
                st.markerFormId = o.contains("marker") && o["marker"].is_number_integer() ? o["marker"].get<std::uint32_t>() : 0;
                st.location = Str(o, "location");
                st.cell = Str(o, "cell");
                if (const auto& pos = Array(o, "pos"); pos.size() == 3 && pos[0].is_number() && pos[1].is_number() && pos[2].is_number()) {
                    st.x = pos[0].get<float>();
                    st.y = pos[1].get<float>();
                    st.z = pos[2].get<float>();
                }
                if (!st.id.empty() && !FindStation(s, st.id)) {
                    s.stations.push_back(std::move(st));
                }
            }
            for (const auto* key : { "unitStations", "memberStations" }) {
                auto& target = std::string_view(key) == "unitStations" ? s.unitStations : s.memberStations;
                for (const auto& pair : Array(doc, key)) {
                    if (pair.is_array() && pair.size() == 2 && pair[0].is_string() && pair[1].is_string()) {
                        target.emplace_back(pair[0].get<std::string>(), pair[1].get<std::string>());
                    }
                }
            }
            s.parkingMarker = doc.contains("parkingMarker") && doc["parkingMarker"].is_number_integer() ? doc["parkingMarker"].get<std::uint32_t>() : 0;
            s.nextStation = Int(doc, "nextStation", 1);
            // 0.3.2 intel history: missing in older co-saves, lenient on bad entries
            if (doc.contains("intelHistory") && doc["intelHistory"].is_object()) {
                const auto& ih = doc["intelHistory"];
                for (const auto& r : Array(ih, "recent")) {
                    if (!r.is_string()) continue;
                    auto id = r.get<std::string>();
                    if (id.size() <= 256) s.intelHistory.recent.push_back(std::move(id));
                }
                for (const auto& p : Array(ih, "lastDays")) {
                    if (p.is_array() && p.size() == 2 && p[0].is_string() && p[1].is_number()) {
                        auto id = p[0].get<std::string>();
                        const float day = p[1].get<float>();
                        if (id.size() <= 256 && std::isfinite(day)) {
                            s.intelHistory.lastDays.emplace_back(std::move(id), day);
                        }
                    }
                }
                // Cooldown memory is a cache, not history: a damaged co-save must not grow it forever.
                if (s.intelHistory.lastDays.size() > 64) {
                    s.intelHistory.lastDays.erase(
                        s.intelHistory.lastDays.begin(),
                        s.intelHistory.lastDays.begin() +
                            static_cast<std::ptrdiff_t>(s.intelHistory.lastDays.size() - 64));
                }
                for (const auto& t : Array(ih, "recentTopics")) {
                    if (!t.is_number_integer()) continue;
                    const int topic = t.get<int>();
                    if (topic >= 0 && topic <= static_cast<int>(IntelTopic::Roster)) {
                        s.intelHistory.recentTopics.push_back(topic);
                    }
                }
                if (s.intelHistory.recentTopics.size() > IntelHistory::kTopicLimit) {
                    s.intelHistory.recentTopics.erase(
                        s.intelHistory.recentTopics.begin(),
                        s.intelHistory.recentTopics.begin() +
                            static_cast<std::ptrdiff_t>(s.intelHistory.recentTopics.size() - IntelHistory::kTopicLimit));
                }
                const float briefingDay = Num(ih, "lastBriefing", -1.0f);
                s.intelHistory.lastBriefing = std::isfinite(briefingDay)
                    ? std::clamp(briefingDay, -1.0f, 1.0e6f) : -1.0f;
                s.intelHistory.briefings = std::clamp(Int(ih, "briefings", 0), 0, 1000000);
                if (s.intelHistory.recent.size() > IntelHistory::kRecentLimit) {
                    s.intelHistory.recent.erase(s.intelHistory.recent.begin(),
                        s.intelHistory.recent.begin() + static_cast<std::ptrdiff_t>(s.intelHistory.recent.size() - IntelHistory::kRecentLimit));
                }
            }
        } catch (const std::exception& e) {
            a_report.Add(Severity::Error, "C03", "co-save", std::string("unexpected structure: ") + e.what());
            return DecodeResult::Invalid;
        }

        // keep order numbers monotonic even if nextOrder was damaged
        for (const auto& o : s.orders) {
            s.nextOrder = std::max(s.nextOrder, o.number + 1);
        }
        // station ids are never reused
        for (const auto& st : s.stations) {
            if (st.id.size() > 2 && st.id.size() < 11 && st.id.starts_with("st") && std::all_of(st.id.begin() + 2, st.id.end(), [](unsigned char ch) { return std::isdigit(ch); })) {
                s.nextStation = std::max(s.nextStation, std::stoi(st.id.substr(2)) + 1);
            }
        }
        // v0.2 statuses: designate / recruiting -> not joined (also in schema 3 data written by hand)
        for (auto& m : s.members) {
            if (m.status == MemberStatus::Designate || m.status == MemberStatus::Recruiting) m.status = MemberStatus::NotJoined;
        }
        for (auto& m : s.extraMembers) {
            if (m.status == MemberStatus::Designate || m.status == MemberStatus::Recruiting) m.status = MemberStatus::NotJoined;
        }
        if (structureMissing) {
            MigrateStructureV3(s, a_sources, a_report);
        }
        if (loreMigrated) {
            const GameDate date = s.orders.empty() ? GameDate{} : s.orders.back().date;
            s.IssueOrder(date, OrderKind::LoreMigration, {});
        }
        s.schemaVersion = WarbandState::kSchemaVersion;
        a_state = std::move(s);
        return DecodeResult::Ok;
    }

    std::string MapLegacyPost(std::string_view a_post)
    {
        // squadN.<role> (N = 1..3)
        if (a_post.size() > 7 && a_post.starts_with("squad") && a_post[6] == '.' && a_post[5] >= '1' && a_post[5] <= '3') {
            const std::string squad(a_post.substr(0, 6));
            const auto        role = a_post.substr(7);
            if (role == "leader" || role == "melee") return squad + ".guard";
            if (role == "ranged") return squad + ".archer";
            if (role == "mage") return squad + ".mage";
            return {};   // healer: removed
        }
        if (a_post == "regiment.surgeon") return "infirmary.chief";
        if (a_post == "dragonguard.leader") return "regiment2.commander";
        static constexpr std::string_view kRemoved[] = { "staff.seniorOfficer", "logistics.clerk", "logistics.storekeeper", "logistics.armourer", "intel.scout",
            "hq.shieldGuard", "logistics.chestKeeper", "special.mascot" };
        if (std::ranges::find(kRemoved, a_post) != std::end(kRemoved)) return {};
        return std::string(a_post);   // unchanged id (dropped below when the post does not exist)
    }

    int MigrateStructureV3(WarbandState& s, const MigrationSources& a_sources, ValidationReport& a_report)
    {
        const auto statusOf = [&](const std::string& a_id) {
            const auto* ms = s.FindMember(a_id);
            return ms ? ms->status : MemberStatus::NotJoined;
        };
        if (!a_sources.generic) {
            // no structure to migrate to: only members in the warband keep posts; Compose uses the preset structure
            std::erase_if(s.assignments, [&](const Assignment& a) { return statusOf(a.member) != MemberStatus::Active; });
            a_report.Add(Severity::Info, "C07", "co-save", "migrated from schema 2 without a structure (preset structure used)");
            return 0;
        }
        const Roster& generic = *a_sources.generic;
        s.units = generic.units;
        s.posts = generic.posts;

        const GameDate date = s.orders.empty() ? GameDate{} : s.orders.back().date;
        const int      order = s.IssueOrder(date, OrderKind::Restructure, {});

        // ---------------------------------------------------------------- members: keep everybody the save knows
        std::unordered_map<std::string, const PlanMember*> legacy;
        if (a_sources.legacy) {
            for (const auto& lm : *a_sources.legacy) legacy.emplace(lm.member.id, &lm);
        }
        const auto known = [&](const std::string& a_id) {
            return generic.FindMember(a_id) || std::ranges::find(s.extraMembers, a_id, &Member::id) != s.extraMembers.end();
        };
        int copied = 0;
        for (const auto& ms : s.members) {
            if (known(ms.id)) continue;
            if (const auto it = legacy.find(ms.id); it != legacy.end()) {
                auto m = it->second->member;
                m.status = ms.status;
                m.plannedPost.clear();
                s.extraMembers.push_back(std::move(m));
                ++copied;
            } else {
                a_report.Add(Severity::Warning, "C08", "member " + ms.id, "no definition found for this member");
            }
        }
        // v0.2 preset members this save never stored (preset grew after the save): not joined, with their planned post
        struct Pending
        {
            std::string member;
            std::string oldPost;
        };
        std::vector<Pending> pending;
        if (a_sources.legacy) {
            for (const auto& lm : *a_sources.legacy) {
                const auto& id = lm.member.id;
                if (s.FindMember(id) || known(id)) continue;
                auto m = lm.member;
                m.status = MemberStatus::NotJoined;
                m.plannedPost.clear();
                s.extraMembers.push_back(std::move(m));
                s.members.push_back({ id, MemberStatus::NotJoined });
                if (!lm.member.plannedPost.empty()) pending.push_back({ id, lm.member.plannedPost });
                if (!lm.rank.empty() && std::ranges::find(s.grants, id, &RankGrant::member) == s.grants.end()) {
                    // The v0.2 table still holds 13-rank codes. The JSON-level conversion only touches what the
                    // save already stored, so convert here too (R9 of the old ladder is not the Captain's rank).
                    const auto        lore = RankSystem::LoreRank(lm.rank);
                    const std::string rank = lore.empty() ? lm.rank : std::string(lore);
                    s.grants.push_back({ id, rank, {}, date.days });
                    s.rankHistory.push_back({ order, date, id, {}, rank, ChangeKind::Initial });
                }
                ++copied;
            }
        }

        // ---------------------------------------------------------------- posts
        std::unordered_map<std::string, int> held;
        const auto slotsOf = [&](const std::string& a_post) {
            const auto it = std::ranges::find(s.posts, a_post, &Post::id);
            return it == s.posts.end() ? 0 : it->slots;
        };
        const auto isMelee = [](const std::string& a_post) { return a_post.ends_with(".melee"); };

        std::vector<Assignment>  kept;
        std::vector<std::string> unassigned;
        std::vector<Pending>     planned;   // not joined: old post -> planned post
        // squad leaders and other direct mappings first, then melee posts (only to a guard post still vacant)
        for (const bool meleePass : { false, true }) {
            for (const auto& a : s.assignments) {
                if (isMelee(a.post) != meleePass) continue;
                if (statusOf(a.member) != MemberStatus::Active) {
                    if (statusOf(a.member) == MemberStatus::NotJoined) planned.push_back({ a.member, a.post });
                    continue;
                }
                const auto target = MapLegacyPost(a.post);
                if (!target.empty() && held[target] < slotsOf(target)) {
                    ++held[target];
                    auto moved = a;
                    moved.post = target;
                    kept.push_back(std::move(moved));
                    if (target != a.post) s.postHistory.push_back({ order, date, a.member, target, ChangeKind::Transferred });
                } else {
                    unassigned.push_back(a.member);
                    s.postHistory.push_back({ order, date, a.member, a.post, ChangeKind::Dismissed });
                }
            }
        }
        s.assignments = std::move(kept);

        // planned posts: same mapping; a post is planned for as many people as it has free slots
        planned.insert(planned.end(), pending.begin(), pending.end());
        std::stable_partition(planned.begin(), planned.end(), [&](const Pending& p) { return !isMelee(p.oldPost); });
        for (const auto& p : planned) {
            auto it = std::ranges::find(s.extraMembers, p.member, &Member::id);
            if (it == s.extraMembers.end()) continue;   // a preset member (not changeable)
            const auto target = MapLegacyPost(p.oldPost);
            if (!target.empty() && held[target] < slotsOf(target)) {
                ++held[target];
                it->plannedPost = target;
            } else {
                it->plannedPost.clear();
            }
        }

        std::string list;
        for (const auto& id : unassigned) list += (list.empty() ? "" : ",") + id;
        if (!list.empty()) {
            s.orders.back().args.emplace_back("unassigned", list);
        }
        a_report.Add(Severity::Info, "C07", "co-save",
            std::format("migrated from schema 2 (order {}): {} member definition(s) kept, {} member(s) unassigned", order, copied, unassigned.size()));
        return order;
    }

    std::string_view ToString(DecodeResult a_result)
    {
        switch (a_result) {
        case DecodeResult::Ok: return "ok";
        case DecodeResult::Empty: return "empty";
        case DecodeResult::BadJson: return "invalid JSON";
        case DecodeResult::TooNew: return "made by a newer version";
        case DecodeResult::Invalid: return "invalid structure";
        }
        return "unknown";
    }
}
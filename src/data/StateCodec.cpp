#include "data/StateCodec.h"

#include <algorithm>
#include <cctype>
#include <format>

#include <nlohmann/json.hpp>

#include "domain/Names.h"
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
            if (!m.identityFaction.empty()) o["identityFaction"] = m.identityFaction;
            if (m.nexusId) o["nexusId"] = *m.nexusId;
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
        return doc.dump();
    }

    DecodeResult Decode(const std::string& a_text, WarbandState& a_state, ValidationReport& a_report)
    {
        if (a_text.empty()) {
            return DecodeResult::Empty;
        }
        json doc = json::parse(a_text, nullptr, false);
        if (doc.is_discarded() || !doc.is_object()) {
            a_report.Add(Severity::Error, "C01", "co-save", "record is not valid JSON");
            return DecodeResult::BadJson;
        }
        const int schema = doc.value("schema", 0);
        if (schema > WarbandState::kSchemaVersion) {
            a_report.Add(Severity::Error, "C02", "co-save", "made by a newer version (schema " + std::to_string(schema) + ")");
            return DecodeResult::TooNew;
        }
        if (!Migrate(doc, a_report)) {
            return DecodeResult::Invalid;
        }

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
                m.identityFaction = Str(o, "identityFaction");
                m.status = Enum(o, "status", Names::kMemberStatus, MemberStatus::Active, a_report);
                m.track = Enum(o, "track", Names::kTrack, Track::Smart, a_report);
                if (o.contains("nexusId") && o["nexusId"].is_number_unsigned()) m.nexusId = o["nexusId"].get<std::uint32_t>();
                for (const auto& f : Array(o, "forms")) {
                    if (auto ref = f.is_string() ? FormRef::Parse(f.get<std::string>()) : std::nullopt) m.forms.push_back(*ref);
                }
                if (!m.id.empty()) s.extraMembers.push_back(std::move(m));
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
        a_state = std::move(s);
        return DecodeResult::Ok;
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
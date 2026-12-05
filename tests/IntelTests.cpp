#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "data/StateCodec.h"
#include "domain/IntelArbiter.h"
#include "domain/State.h"

using namespace SW;
using namespace SW::Domain;

namespace
{
    IntelFact Fact(std::string a_id, int a_priority, int a_cooldown = 0)
    {
        IntelFact f;
        f.id = std::move(a_id);
        f.templateKey = "intel.line." + f.id;
        f.priority = a_priority;
        f.cooldownDays = a_cooldown;
        return f;
    }

    std::vector<std::string> Ids(const std::vector<IntelFact>& a_facts)
    {
        std::vector<std::string> out;
        for (const auto& f : a_facts) out.push_back(f.id);
        return out;
    }

    std::vector<int> Topics(const std::vector<IntelFact>& a_facts)
    {
        std::vector<int> out;
        for (const auto& f : a_facts) out.push_back(static_cast<int>(TopicOf(f)));
        return out;
    }

    bool WindowsUnique(const std::vector<int>& a_topics, std::size_t a_window)
    {
        for (std::size_t i = 0; i + a_window <= a_topics.size(); ++i) {
            for (std::size_t a = 0; a < a_window; ++a) {
                for (std::size_t b = a + 1; b < a_window; ++b) {
                    if (a_topics[i + a] == a_topics[i + b]) return false;
                }
            }
        }
        return true;
    }

    bool HasGlobalCondition(const nlohmann::json& a_topic, const char* a_glob, int a_value)
    {
        for (const auto& response : a_topic.value("responses", nlohmann::json::array())) {
            for (const auto& cond : response.value("conditions", nlohmann::json::array())) {
                if (cond.value("func", "") == "GetGlobalValue" && cond.value("form", "") == a_glob &&
                    cond.value("op", "") == "==" && cond.value("value", -1) == a_value) {
                    return true;
                }
            }
        }
        return false;
    }
}

TEST_CASE("IntelHistory: last day, id ring and three-briefing topic ring", "[intel]")
{
    IntelHistory h;
    CHECK(h.LastDay("a") == -1.0f);
    h.SetLastDay("a", 10.0f);
    h.SetLastDay("b", 12.0f);
    CHECK(h.LastDay("a") == 10.0f);
    h.SetLastDay("a", 20.0f);   // replaces, does not duplicate
    CHECK(h.LastDay("a") == 20.0f);
    CHECK(h.lastDays.size() == 2);

    for (int i = 0; i < 20; ++i) h.Push("f" + std::to_string(i));
    CHECK(h.recent.size() == IntelHistory::kRecentLimit);
    CHECK(h.recent.front() == "f8");
    CHECK(h.recent.back() == "f19");

    for (int i = 1; i <= 5; ++i) h.PushTopic(static_cast<IntelTopic>(i));
    CHECK(h.recentTopics.size() == IntelHistory::kTopicLimit);
    CHECK(h.recentTopics == std::vector<int>{ 3, 4, 5 });
}

TEST_CASE("TopicOf maps fact ids to the ESP selector categories", "[intel]")
{
    CHECK(TopicOf(Fact("intel.place.near", 2)) == IntelTopic::Place);
    CHECK(TopicOf(Fact("intel.mainquest.MQ101.1000", 2)) == IntelTopic::MainQuest);
    CHECK(TopicOf(Fact("intel.roster.gap.legion", 0)) == IntelTopic::Roster);
    CHECK(TopicOf(Fact("something.else", 2)) == IntelTopic::None);
}

TEST_CASE("PersonaIndexOf maps each identity to its ESP selector", "[intel]")
{
    CHECK(PersonaIndexOf("SW_ID_Serana") == 1);
    CHECK(PersonaIndexOf("SW_ID_Recorder") == 2);
    CHECK(PersonaIndexOf("SW_ID_Aniya") == 3);
    CHECK(PersonaIndexOf("SW_ID_Sofia") == 4);
    CHECK(PersonaIndexOf("SW_ID_Ashe") == 5);
    CHECK(PersonaIndexOf("SW_ID_Lydia") == 6);
    CHECK(PersonaIndexOf("SW_ID_Neisa") == 7);
    CHECK(PersonaIndexOf("SW_ID_Aphrodelyn") == 8);
    CHECK(PersonaIndexOf("SW_ID_Onean") == 9);
    CHECK(PersonaIndexOf("SW_ID_Auri") == 10);
    CHECK(PersonaIndexOf("SW_ID_Altair") == 11);
    CHECK(PersonaIndexOf("SW_ID_Yuki") == 12);

    CHECK(PersonaIndexOf("SW_ID_SofiaVariant") == 4);   // variant identities keep the persona
    CHECK(PersonaIndexOf("SW_ID_Unknown") == 0);
    CHECK(PersonaIndexOf("") == 0);
}

TEST_CASE("Select: P0 is band-weighted, not repeated by fact count", "[intel]")
{
    const std::vector<IntelFact> pool{
        Fact("intel.roster.gap.a", 0), Fact("intel.roster.gap.b", 0), Fact("intel.roster.gap.c", 0),
        Fact("intel.bounty.hold", 1), Fact("intel.mainquest.MQ101.1", 2), Fact("intel.weather.rain", 3),
    };

    IntelHistory            h;
    std::vector<int>        leads;
    int                     p0Leads = 0;
    for (int day = 0; day < 40; ++day) {
        const auto chosen = Select(pool, h, static_cast<float>(day), 2,
                                   static_cast<std::uint32_t>(day * 31 + 7));
        REQUIRE(chosen.size() == 2);
        CHECK(Topics(chosen)[0] != Topics(chosen)[1]);   // one topic per briefing
        if (chosen.front().priority == 0) ++p0Leads;
        leads.push_back(static_cast<int>(TopicOf(chosen.front())));
        Record(h, chosen, static_cast<float>(day));
    }

    // Three roster gaps are one P0 band, not five weighted votes: no establishment-gap monologue.
    CHECK(p0Leads > 0);
    CHECK(p0Leads < 20);
    CHECK(WindowsUnique(leads, 3));   // hard anti-repeat: any three briefings in a row are unique
}

TEST_CASE("Select: anti-repeat is applied before weighting, including P0", "[intel]")
{
    IntelHistory h;
    h.PushTopic(IntelTopic::Roster);
    h.PushTopic(IntelTopic::MainQuest);
    h.PushTopic(IntelTopic::SideQuest);

    const std::vector<IntelFact> pool{
        Fact("intel.roster.gap.a", 0), Fact("intel.mainquest.MQ101.1", 2),
        Fact("intel.sidequest.MG1.1", 2), Fact("intel.bounty.hold", 1),
    };
    for (std::uint32_t seed = 0; seed < 8; ++seed) {
        const auto chosen = Select(pool, h, 10.0f, 2, seed);
        REQUIRE(chosen.size() == 2);
        CHECK(TopicOf(chosen.front()) == IntelTopic::Bounty);   // the only fresh topic leads
        CHECK(Topics(chosen)[0] != Topics(chosen)[1]);
    }
}

TEST_CASE("Select: cooldown is honoured and malformed facts are dropped", "[intel]")
{
    IntelHistory h;
    h.SetLastDay("intel.station.lost.cd", 98.0f);
    h.Push("intel.station.recent");

    const auto out = Select({ Fact("intel.station.lost.cd", 2, 3),
                              Fact("intel.station.recent", 2),
                              Fact("intel.station.fresh", 2) }, h, 100.0f);
    CHECK(Ids(out) == std::vector<std::string>{ "intel.station.fresh" });

    IntelFact noKey = Fact("intel.station.noKey", 1);
    noKey.templateKey.clear();
    IntelFact noId = Fact("", 1);
    CHECK(Select({ noKey, noId, Fact("intel.station.ok", 1) }, {}, 1.0f).size() == 1);
    h.SetLastDay("intel.station.cdOnly", 100.0f);
    CHECK(Select({ Fact("intel.station.cdOnly", 2, 5) }, h, 101.0f).empty());
    CHECK(Select({}, {}, 100.0f).empty());
    CHECK(Select({ Fact("intel.station.ok", 1) }, {}, 100.0f, 0).empty());
}

TEST_CASE("Select: deterministic for a seed, rotates across nearby seeds", "[intel]")
{
    const std::vector<IntelFact> pool{ Fact("intel.station.a", 2), Fact("intel.station.b", 2),
                                       Fact("intel.station.c", 2), Fact("intel.station.d", 2) };
    const auto first = Ids(Select(pool, {}, 1.0f, 2, 42));
    const auto again = Ids(Select(pool, {}, 1.0f, 2, 42));
    CHECK(first == again);
    CHECK(first.size() == 1);   // same topic: only one fact per briefing

    std::vector<std::string> seen;
    for (std::uint32_t seed = 320; seed < 324; ++seed) {
        seen.push_back(Select(pool, {}, 1.0f, 2, seed).front().id);
    }
    std::ranges::sort(seen);
    CHECK(std::ranges::unique(seen).begin() != seen.end());   // nearby seeds must not stick
}

TEST_CASE("Select: graceful fallback when only two topics exist", "[intel]")
{
    const std::vector<IntelFact> pool{ Fact("intel.mainquest.a", 2), Fact("intel.sidequest.a", 2) };
    IntelHistory h;
    std::vector<int> leads;
    for (int day = 0; day < 8; ++day) {
        const auto chosen = Select(pool, h, static_cast<float>(day), 2, static_cast<std::uint32_t>(day + 11));
        REQUIRE(chosen.size() == 2);
        CHECK(Topics(chosen)[0] != Topics(chosen)[1]);
        leads.push_back(static_cast<int>(TopicOf(chosen.front())));
        Record(h, chosen, static_cast<float>(day));
    }
    CHECK(h.recentTopics.size() == IntelHistory::kTopicLimit);
    // With only two topics in the whole world a strict three-distinct window is impossible;
    // the fallback must at least never show the same lead three briefings in a row.
    for (std::size_t i = 2; i < leads.size(); ++i) {
        CHECK_FALSE((leads[i] == leads[i - 1] && leads[i] == leads[i - 2]));
    }
}

TEST_CASE("Record: writes cooldown days, id memory and the lead topic", "[intel]")
{
    IntelHistory h;
    const std::vector<IntelFact> picked{ Fact("intel.bounty.hold", 1, 2), Fact("intel.mainquest.a", 2, 4) };
    Record(h, picked, 50.0f);
    CHECK(h.LastDay("intel.bounty.hold") == 50.0f);
    CHECK(h.LastDay("intel.mainquest.a") == 50.0f);
    CHECK(h.lastBriefing == 50.0f);
    CHECK(h.briefings == 1);
    CHECK(h.recent == std::vector<std::string>{ "intel.bounty.hold", "intel.mainquest.a" });
    CHECK(h.recentTopics == std::vector<int>{ static_cast<int>(IntelTopic::Bounty) });
}

TEST_CASE("IntelHistory: co-save round trip without a schema bump", "[intel][codec]")
{
    WarbandState state;
    state.intelHistory.Push("intel.place.near");
    state.intelHistory.Push("intel.bounty.whiterun");
    state.intelHistory.SetLastDay("intel.place.near", 33.5f);
    state.intelHistory.PushTopic(IntelTopic::Place);
    state.intelHistory.PushTopic(IntelTopic::Bounty);
    state.intelHistory.lastBriefing = 33.5f;
    state.intelHistory.briefings = 7;

    const auto text = Data::Encode(state);
    CHECK(text.find("intelHistory") != std::string::npos);
    CHECK(text.find("recentTopics") != std::string::npos);
    CHECK(text.find("\"schema\":4") != std::string::npos);   // docs/18 5.4 option A

    ValidationReport report;
    WarbandState     back;
    REQUIRE(Data::Decode(text, back, report) == Data::DecodeResult::Ok);
    CHECK(back.intelHistory == state.intelHistory);
    CHECK(Data::Encode(back) == text);

    // A 0.3.1-style record without the field still decodes with defaults.
    WarbandState old;
    REQUIRE(Data::Decode(R"({"schema":4,"nextOrder":1})", old, report) == Data::DecodeResult::Ok);
    CHECK(old.intelHistory == IntelHistory{});
    CHECK(old.schemaVersion == WarbandState::kSchemaVersion);
}

TEST_CASE("Select: early two-topic window never repeats adjacently across bands", "[intel]")
{
    const std::vector<IntelFact> pool{ Fact("intel.roster.gap.a", 0), Fact("intel.mainquest.a", 2) };
    IntelHistory             h;
    std::vector<int>         leads;
    for (int day = 0; day < 5; ++day) {
        const auto chosen = Select(pool, h, static_cast<float>(day), 2, static_cast<std::uint32_t>(day + 7));
        REQUIRE(chosen.size() == 2);
        leads.push_back(static_cast<int>(TopicOf(chosen.front())));
        Record(h, chosen, static_cast<float>(day));
    }
    CHECK(std::ranges::adjacent_find(leads) == leads.end());   // M-1: even before the ring is full
    CHECK(h.recentTopics.size() == IntelHistory::kTopicLimit);
}

TEST_CASE("Select: unknown topics are dropped instead of playing the empty line", "[intel]")
{
    const auto out = Select({ Fact("unknown.fact", 1), Fact("intel.station.ok", 2) }, {}, 1.0f);
    CHECK(Ids(out) == std::vector<std::string>{ "intel.station.ok" });
}

TEST_CASE("IntelHistory: damaged co-save fields are clamped", "[intel][codec]")
{
    ValidationReport report;
    WarbandState     state;
    const auto       text = R"({"schema":4,"intelHistory":{"recent":["ok",123,"x"],)"
                            R"("lastDays":[["a",1],["b","bad"]],)"
                            R"("recentTopics":[11,-1,3],"lastBriefing":"x","briefings":-5}})";
    REQUIRE(Data::Decode(text, state, report) == Data::DecodeResult::Ok);
    CHECK(state.intelHistory.recent == std::vector<std::string>{ "ok", "x" });
    CHECK(state.intelHistory.lastDays.size() == 1);
    CHECK(state.intelHistory.recentTopics == std::vector<int>{ 3 });
    CHECK(state.intelHistory.lastBriefing == -1.0f);
    CHECK(state.intelHistory.briefings == 0);
}

TEST_CASE("IntelHistory: lastDays is capped at 64 entries", "[intel][codec]")
{
    std::ostringstream json;
    json << R"({"schema":4,"intelHistory":{"lastDays":[)";
    for (int i = 0; i < 70; ++i) {
        if (i) json << ',';
        json << "[\"f" << i << "\"," << i << ']';
    }
    json << "]}}";

    ValidationReport report;
    WarbandState     state;
    REQUIRE(Data::Decode(json.str(), state, report) == Data::DecodeResult::Ok);
    CHECK(state.intelHistory.lastDays.size() == 64);
    CHECK(state.intelHistory.lastDays.front().first == "f6");
    CHECK(state.intelHistory.lastDays.back().first == "f69");
}

TEST_CASE("ESP contract: selector values and persona keys match the domain constants", "[intel][esp]")
{
    using nlohmann::json;
    const std::string root = SW_SOURCE_DIR;

    std::ifstream pluginFile(root + "/esp/src/plugin.json");
    REQUIRE(pluginFile.good());
    const auto plugin = json::parse(pluginFile);

    const json* l2 = nullptr;
    const json* l4 = nullptr;
    for (const auto& topic : plugin.at("topics")) {
        if (topic.value("edid", "") == "SW_IntelL2") l2 = &topic;
        if (topic.value("edid", "") == "SW_IntelL4") l4 = &topic;
    }
    REQUIRE(l2 != nullptr);
    REQUIRE(l4 != nullptr);
    for (int i = 1; i <= static_cast<int>(IntelTopic::Roster); ++i) {
        CHECK(HasGlobalCondition(*l2, "SW_IntelSelect", i));
    }
    for (int i = 1; i <= 12; ++i) {
        CHECK(HasGlobalCondition(*l4, "SW_IntelPersona", i));
    }

    std::ifstream enFile(root + "/data/SKSE/Plugins/SkyrimWarband/lang/en/ui.json");
    std::ifstream zhFile(root + "/localization/zh-CN/SKSE/Plugins/SkyrimWarband/lang/zh-CN/ui.json");
    REQUIRE(enFile.good());
    REQUIRE(zhFile.good());
    const auto en = json::parse(enFile);
    const auto zh = json::parse(zhFile);
    for (const auto& response : l4->at("responses")) {
        const auto key = response.at("key").get<std::string>();
        if (key.starts_with("intel.persona.")) {
            CHECK(en.contains(key));
            CHECK(zh.contains(key));
        }
    }

    // The repository mirror must be the 0.3.2 map; a stale 0.3.1 map silently disables everything.
    std::ifstream formsFile(root + "/data/SKSE/Plugins/SkyrimWarband/esp_forms.json");
    REQUIRE(formsFile.good());
    const auto forms = json::parse(formsFile).at("forms");
    CHECK(forms.contains("SW_IntelSelect"));
    CHECK(forms.contains("SW_IntelPersona"));
    CHECK(forms.contains("INFO:SW_IntelTopic:intel.layer.1"));
    std::size_t l2Infos = 0, l4Infos = 0;
    for (const auto& [edid, unused] : forms.items()) {
        if (edid.starts_with("INFO:SW_IntelL2:intel.cat.")) ++l2Infos;
        if (edid.starts_with("INFO:SW_IntelL4:intel.persona.")) ++l4Infos;
    }
    CHECK(l2Infos == 11);   // ten categories + the intel.cat.none fallback
    CHECK(l4Infos == 13);   // twelve followers + the persona fallback
}

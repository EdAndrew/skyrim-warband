#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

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
}

TEST_CASE("IntelHistory: last day and ring buffer", "[intel]")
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
}

TEST_CASE("Select: P0 mandatory, P1 at most one, cap of two", "[intel]")
{
    const std::vector<IntelFact> in{ Fact("p3", 3), Fact("p1a", 1), Fact("p0a", 0), Fact("p1b", 1), Fact("p0b", 0), Fact("p2", 2) };
    const auto out = Select(in, {}, 100.0f);
    CHECK(out.size() == 2);
    CHECK(out[0].priority == 0);
    CHECK(out[1].priority == 0);
    CHECK(Ids(out) == std::vector<std::string>{ "p0a", "p0b" });

    const auto one = Select({ Fact("p1a", 1), Fact("p1b", 1), Fact("p2", 2) }, {}, 100.0f);
    CHECK(one.size() == 2);   // at most one P1, then one P2 to fill the cap
    CHECK(one[0].priority == 1);
    CHECK(one[1].priority == 2);
}

TEST_CASE("Select: P2 fills the second slot, P3 is filler only", "[intel]")
{
    const auto withHigh = Select({ Fact("p1", 1), Fact("p2", 2), Fact("p3", 3) }, {}, 100.0f);
    CHECK(Ids(withHigh) == std::vector<std::string>{ "p1", "p2" });

    const auto onlyLow = Select({ Fact("p3a", 3), Fact("p3b", 3) }, {}, 100.0f);
    CHECK(onlyLow.size() == 1);
    CHECK(onlyLow[0].priority == 3);

    CHECK(Select({}, {}, 100.0f).empty());
    CHECK(Select({ Fact("x", 1) }, {}, 100.0f, 0).empty());
}

TEST_CASE("Select: cooldown and anti-repeat filtering", "[intel]")
{
    IntelHistory h;
    h.SetLastDay("cd", 98.0f);
    h.Push("recent");

    const auto out = Select({ Fact("cd", 2, 3), Fact("recent", 2), Fact("fresh", 2) }, h, 100.0f);
    CHECK(Ids(out) == std::vector<std::string>{ "fresh" });   // 100-98 < 3 days; recent is filtered

    // P0 ignores anti-repeat but still honours cooldown
    IntelHistory h2;
    h2.Push("p0");
    h2.SetLastDay("p0cd", 18.0f);   // 20 - 18 < 5 days -> still cooling down
    const auto urgent = Select({ Fact("p0", 0), Fact("p0cd", 0, 5) }, h2, 20.0f);
    CHECK(Ids(urgent) == std::vector<std::string>{ "p0" });
    IntelHistory h3;
    h3.SetLastDay("p0", 18.0f);
    h3.Push("p0");
    CHECK(Select({ Fact("p0", 0) }, h3, 20.0f).size() == 1);   // no cooldown -> still reported
    IntelHistory h4;
    h4.SetLastDay("p0cd", 98.0f);
    CHECK(Select({ Fact("p0cd", 0, 5) }, h4, 100.0f).empty());
}

TEST_CASE("Select: malformed facts are dropped, same seed is deterministic", "[intel]")
{
    IntelFact noKey = Fact("noKey", 1);
    noKey.templateKey.clear();
    IntelFact noId = Fact("", 1);
    const auto out = Select({ noKey, noId, Fact("ok", 1) }, {}, 1.0f);
    CHECK(Ids(out) == std::vector<std::string>{ "ok" });

    const std::vector<IntelFact> pool{ Fact("a", 2), Fact("b", 2), Fact("c", 2), Fact("d", 2) };
    const auto first = Ids(Select(pool, {}, 1.0f, 2, 42));
    const auto again = Ids(Select(pool, {}, 1.0f, 2, 42));
    CHECK(first == again);           // same seed -> same choice
    CHECK(first.size() == 1);        // one P2 band slot (docs/18 5.2)

    // Nearby seeds must actually rotate the band: folding the seed into a sort hash used to keep
    // the same winner for seeds 321..324, repeating one topic for twenty briefings.
    std::vector<std::string> seen;
    for (std::uint32_t seed = 320; seed < 324; ++seed) {
        seen.push_back(Select(pool, {}, 1.0f, 2, seed).front().id);
    }
    std::ranges::sort(seen);
    CHECK(std::ranges::unique(seen).begin() == seen.end());
}

TEST_CASE("Record: writes cooldown day and anti-repeat memory", "[intel]")
{
    IntelHistory h;
    const std::vector<IntelFact> picked{ Fact("a", 1, 2), Fact("b", 2, 4) };
    Record(h, picked, 50.0f);
    CHECK(h.LastDay("a") == 50.0f);
    CHECK(h.LastDay("b") == 50.0f);
    CHECK(h.lastBriefing == 50.0f);
    CHECK(h.briefings == 1);
    CHECK(h.recent == std::vector<std::string>{ "a", "b" });

    // Three consecutive briefings never repeat a line when the pool is large enough
    const std::vector<IntelFact> pool{ Fact("a", 2), Fact("b", 2), Fact("c", 2), Fact("d", 2), Fact("e", 2), Fact("f", 2) };
    IntelHistory hist;
    std::vector<std::string> seen;
    for (int day = 0; day < 3; ++day) {
        const auto chosen = Select(pool, hist, static_cast<float>(day), 2, static_cast<std::uint32_t>(day * 7 + 1));
        for (const auto& f : chosen) seen.push_back(f.id);
        Record(hist, chosen, static_cast<float>(day));
    }
    CHECK(seen.size() == 3);   // one line per briefing when only P2 candidates exist
    std::ranges::sort(seen);
    CHECK(std::ranges::adjacent_find(seen) == seen.end());
}

TEST_CASE("IntelHistory: co-save round trip without a schema bump", "[intel][codec]")
{
    WarbandState state;
    state.intelHistory.Push("intel.place.near");
    state.intelHistory.Push("intel.bounty.whiterun");
    state.intelHistory.SetLastDay("intel.place.near", 33.5f);
    state.intelHistory.lastBriefing = 33.5f;
    state.intelHistory.briefings = 7;

    const auto text = Data::Encode(state);
    CHECK(text.find("intelHistory") != std::string::npos);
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

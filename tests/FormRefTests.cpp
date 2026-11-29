#include <catch2/catch_test_macros.hpp>

#include "domain/FormRef.h"

using SW::Domain::FormRef;

TEST_CASE("FormRef parses plugin and hexadecimal local ID", "[formref]")
{
    const auto ref = FormRef::Parse("SofiaFollower.esp|0x0012C4");
    REQUIRE(ref.has_value());
    CHECK(ref->plugin == "SofiaFollower.esp");
    CHECK(ref->localId == 0x0012C4);
}

TEST_CASE("FormRef accepts IDs without prefix, light plugins and surrounding spaces", "[formref]")
{
    CHECK(FormRef::Parse("cat1.esp|800")->localId == 0x800);
    CHECK(FormRef::Parse("Skyrim.esm|0x0A2C8E")->localId == 0x0A2C8E);
    CHECK(FormRef::Parse("Some.esl|0XFFF")->localId == 0xFFF);
    const auto spaced = FormRef::Parse("  Ashe - Fire and Blood.esp | 0x005900 ");
    REQUIRE(spaced.has_value());
    CHECK(spaced->plugin == "Ashe - Fire and Blood.esp");
}

TEST_CASE("FormRef rejects malformed text", "[formref]")
{
    CHECK_FALSE(FormRef::Parse("").has_value());
    CHECK_FALSE(FormRef::Parse("SofiaFollower.esp").has_value());
    CHECK_FALSE(FormRef::Parse("SofiaFollower.txt|0x12C4").has_value());
    CHECK_FALSE(FormRef::Parse("SofiaFollower.esp|").has_value());
    CHECK_FALSE(FormRef::Parse("SofiaFollower.esp|0xZZ").has_value());
    CHECK_FALSE(FormRef::Parse("SofiaFollower.esp|0x1000000").has_value());
}

TEST_CASE("FormRef round-trips through ToString", "[formref]")
{
    const FormRef ref{ "Follower Altair.esp", 0x11635C };
    CHECK(ref.ToString() == "Follower Altair.esp|0x11635C");
    CHECK(FormRef::Parse(ref.ToString()) == ref);
}

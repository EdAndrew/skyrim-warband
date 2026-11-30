#include <catch2/catch_test_macros.hpp>

#include "l10n/Completeness.h"

using namespace SW::L10n;

TEST_CASE("L10N-07 key diff finds missing and extra keys", "[l10n]")
{
    const TextTable base{ { "_language.name", "English" }, { "a", "A" }, { "b", "B" }, { "c", "C" }, { "empty", "" } };
    const TextTable translation{ { "_language.name", "Deutsch" }, { "a", "A2" }, { "c", "" }, { "z", "Z" } };

    const auto diff = DiffKeys(base, translation);
    CHECK(diff.missing == std::vector<std::string>{ "b", "c" });  // absent or empty; "empty" needs no text
    CHECK(diff.extra == std::vector<std::string>{ "z" });          // metadata keys are ignored
}

TEST_CASE("L10N-07 a complete translation has no differences", "[l10n]")
{
    const TextTable base{ { "a", "A" }, { "b", "B" } };
    const auto      diff = DiffKeys(base, base);
    CHECK(diff.missing.empty());
    CHECK(diff.extra.empty());
    CHECK(DiffKeys(base, {}).missing.size() == 2);
}

TEST_CASE("L10N-07 versions compare numerically", "[l10n]")
{
    CHECK(CompareVersions("0.1.0", "0.1.0") == 0);
    CHECK(CompareVersions("0.1", "0.1.0") == 0);
    CHECK(CompareVersions("0.9.2", "0.10.0") == -1);
    CHECK(CompareVersions("1.0.0", "0.10.0") == 1);
    CHECK(CompareVersions("0.2.0-beta", "0.2.0") == 0);
}

TEST_CASE("L10N-07 outdated translation", "[l10n]")
{
    CHECK_FALSE(IsOutdated("0.1.0", "0.1.0"));
    CHECK_FALSE(IsOutdated("0.2.0", "0.1.0"));  // made for a newer plugin: not outdated
    CHECK(IsOutdated("0.1.0", "0.2.0"));
    CHECK(IsOutdated("", "0.1.0"));             // no manifest or no targetVersion
}

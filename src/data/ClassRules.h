#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "domain/ClassInference.h"

namespace SW::Data
{
    // Parses classes.json. Lenient on unknown keys; returns nullopt (and fills a_error) when the document
    // is unusable: not an object, no lines, a line without a known skill, a duplicate id, or an unknown system.
    [[nodiscard]] std::optional<Domain::ClassRules> ParseClassRules(std::string_view a_text, std::string* a_error = nullptr);

    // The same rules compiled in, used when the data file is missing or invalid.
    [[nodiscard]] const Domain::ClassRules& DefaultClassRules();
}

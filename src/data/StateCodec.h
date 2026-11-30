#pragma once

#include <string>

#include "domain/State.h"
#include "domain/Validation.h"

// Text format of the co-save record: compact UTF-8 JSON with a schema version.
namespace SW::Data
{
    [[nodiscard]] std::string Encode(const Domain::WarbandState& a_state);

    enum class DecodeResult { Ok, Empty, BadJson, TooNew, Invalid };

    // Decodes and migrates to the current schema. Never throws; problems are reported (codes C01..C05).
    [[nodiscard]] DecodeResult Decode(const std::string& a_text, Domain::WarbandState& a_state, Domain::ValidationReport& a_report);

    [[nodiscard]] std::string_view ToString(DecodeResult a_result);
}

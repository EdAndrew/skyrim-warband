#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "domain/Types.h"

namespace SW::Domain
{
    // Member id from a display name: ASCII letters and digits only, lower case. Names without any
    // (for example Chinese names) fall back to the base form's local id. Never collides with the roster.
    [[nodiscard]] std::string MakeMemberId(const Roster& a_roster, std::string_view a_name, std::uint32_t a_localId);
}

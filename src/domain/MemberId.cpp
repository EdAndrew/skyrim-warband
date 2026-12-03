#include "domain/MemberId.h"

#include <cctype>
#include <format>

namespace SW::Domain
{
    std::string MakeMemberId(const Roster& a_roster, std::string_view a_name, std::uint32_t a_localId)
    {
        std::string id;
        for (const char ch : a_name) {
            const auto c = static_cast<unsigned char>(ch);
            if (c < 128 && std::isalnum(c)) {
                id += static_cast<char>(std::tolower(c));
            }
        }
        if (id.empty()) {
            id = std::format("npc{:06x}", a_localId);
        }
        std::string unique = id;
        for (int n = 2; a_roster.FindMember(unique); ++n) {
            unique = id + std::to_string(n);
        }
        return unique;
    }
}

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace SW::Domain
{
    // A form identified by plugin file name and local form ID, independent of load order.
    // Text form: "SofiaFollower.esp|0x0012C4" (the 0x prefix is optional).
    struct FormRef
    {
        std::string   plugin;
        std::uint32_t localId{ 0 };

        [[nodiscard]] static std::optional<FormRef> Parse(std::string_view a_text);
        [[nodiscard]] std::string                   ToString() const;

        friend bool operator==(const FormRef&, const FormRef&) = default;
    };
}

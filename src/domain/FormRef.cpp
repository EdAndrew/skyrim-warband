#include "domain/FormRef.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>

namespace SW::Domain
{
    namespace
    {
        std::string_view Trim(std::string_view a_text)
        {
            while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.front()))) {
                a_text.remove_prefix(1);
            }
            while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.back()))) {
                a_text.remove_suffix(1);
            }
            return a_text;
        }

        bool HasPluginExtension(std::string_view a_name)
        {
            if (a_name.size() < 5) {
                return false;
            }
            std::string ext(a_name.substr(a_name.size() - 4));
            std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return ext == ".esp" || ext == ".esm" || ext == ".esl";
        }
    }

    std::optional<FormRef> FormRef::Parse(std::string_view a_text)
    {
        const auto bar = a_text.find('|');
        if (bar == std::string_view::npos) {
            return std::nullopt;
        }
        const auto plugin = Trim(a_text.substr(0, bar));
        auto       id = Trim(a_text.substr(bar + 1));
        if (!HasPluginExtension(plugin) || id.empty()) {
            return std::nullopt;
        }
        if (id.size() > 2 && id[0] == '0' && (id[1] == 'x' || id[1] == 'X')) {
            id.remove_prefix(2);
        }
        std::uint32_t value = 0;
        const auto [end, ec] = std::from_chars(id.data(), id.data() + id.size(), value, 16);
        if (ec != std::errc{} || end != id.data() + id.size() || value > 0xFFFFFF) {
            return std::nullopt;
        }
        return FormRef{ std::string(plugin), value };
    }

    std::string FormRef::ToString() const
    {
        return std::format("{}|0x{:06X}", plugin, localId);
    }
}

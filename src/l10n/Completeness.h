#pragma once

#include <algorithm>
#include <charconv>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Translation completeness check (L10N-07). Header-only and free of game code so the unit tests can use it.
namespace SW::L10n
{
    using TextTable = std::unordered_map<std::string, std::string>;

    struct KeyDiff
    {
        std::vector<std::string> missing;  // text in the base language, absent or empty in the translation (sorted)
        std::vector<std::string> extra;    // present in the translation but not in the base language (sorted)
    };

    // Keys starting with '_' are metadata (e.g. "_language.name") and are ignored.
    // A key whose base text is empty needs no translation.
    [[nodiscard]] inline KeyDiff DiffKeys(const TextTable& a_base, const TextTable& a_translation)
    {
        KeyDiff diff;
        for (const auto& [key, text] : a_base) {
            if (key.starts_with('_') || text.empty()) {
                continue;
            }
            const auto it = a_translation.find(key);
            if (it == a_translation.end() || it->second.empty()) {
                diff.missing.push_back(key);
            }
        }
        for (const auto& [key, text] : a_translation) {
            if (!key.starts_with('_') && !a_base.contains(key)) {
                diff.extra.push_back(key);
            }
        }
        std::ranges::sort(diff.missing);
        std::ranges::sort(diff.extra);
        return diff;
    }

    // Compares dotted versions part by part as numbers ("0.10.0" > "0.9.2"). Missing parts count as 0;
    // anything after the leading digits of a part ("0-beta") is ignored. Returns -1, 0 or 1.
    [[nodiscard]] inline int CompareVersions(std::string_view a_left, std::string_view a_right)
    {
        const auto nextPart = [](std::string_view& a_text) {
            const auto dot = a_text.find('.');
            const auto part = a_text.substr(0, dot);
            a_text = dot == std::string_view::npos ? std::string_view{} : a_text.substr(dot + 1);
            int value = 0;
            std::from_chars(part.data(), part.data() + part.size(), value);
            return value;
        };
        while (!a_left.empty() || !a_right.empty()) {
            const int left = nextPart(a_left);
            const int right = nextPart(a_right);
            if (left != right) {
                return left < right ? -1 : 1;
            }
        }
        return 0;
    }

    // A translation is outdated when it declares no target version or targets an older plugin version.
    [[nodiscard]] inline bool IsOutdated(std::string_view a_targetVersion, std::string_view a_pluginVersion)
    {
        return a_targetVersion.empty() || CompareVersions(a_targetVersion, a_pluginVersion) < 0;
    }
}

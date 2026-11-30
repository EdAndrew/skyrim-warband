#pragma once

#include "l10n/Completeness.h"

// Localization (L10N). English is the base language and ships with the main mod;
// other languages are provided by separate translation mods that only add
// Data/SKSE/Plugins/SkyrimWarband/lang/<code>/{ui,data}.json.
namespace SW::L10n
{
    struct Language
    {
        std::string code;  // folder name, e.g. "en", "zh-CN"
        std::string name;  // "_language.name" from that folder's ui.json
    };

    // Result of comparing the active translation with the English base (L10N-07), computed by Apply().
    struct Completeness
    {
        std::string code;                // language that was checked
        bool        isBase{ true };      // English is active: nothing to check
        KeyDiff     ui;                  // ui.json keys
        KeyDiff     data;                // data.json keys (file vs file; translations also name preset records, so extras are normal)
        std::string targetVersion;       // manifest.json "targetVersion" of the translation, empty if absent
        std::string pluginVersion;
        bool        outdated{ false };   // targetVersion is older than the plugin or missing

        [[nodiscard]] std::size_t MissingUi() const { return ui.missing.size(); }
        [[nodiscard]] std::size_t ExtraUi() const { return ui.extra.size(); }
        [[nodiscard]] std::size_t MissingData() const { return data.missing.size(); }
        [[nodiscard]] std::size_t ExtraData() const { return data.extra.size(); }
    };

    void Init();

    // a_setting is "auto" (follow the game's sLanguage) or a language code.
    void Apply(const std::string& a_setting);

    [[nodiscard]] const std::string&           CurrentCode();
    [[nodiscard]] const std::string&           GameLanguage();
    [[nodiscard]] const std::vector<Language>& Available();
    [[nodiscard]] std::string                  LanguageName(const std::string& a_code);
    [[nodiscard]] const Completeness&          CurrentCompleteness();

    // Interface string. Falls back to English, then to the key itself.
    [[nodiscard]] const char* T(std::string_view a_key);

    // Interface string with {name} placeholders replaced.
    [[nodiscard]] std::string Format(std::string_view a_key, std::initializer_list<std::pair<std::string_view, std::string>> a_args);
    [[nodiscard]] std::string Format(std::string_view a_key, const std::vector<std::pair<std::string, std::string>>& a_args);

    // Data text (member names, post names, ...) overridden by ID. Falls back to a_fallback.
    [[nodiscard]] std::string Data(std::string_view a_key, std::string_view a_fallback);

    // ImGui label: translated text plus a stable "##id" so widgets keep their state across languages.
    [[nodiscard]] std::string Label(std::string_view a_key, std::string_view a_id);
}
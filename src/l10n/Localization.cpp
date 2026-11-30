#include "l10n/Localization.h"

#include "core/Json.h"
#include "core/Paths.h"

#include <cctype>

namespace SW::L10n
{
    namespace
    {
        using Table = std::unordered_map<std::string, std::string>;

        constexpr std::string_view kBaseLanguage = "en";

        struct State
        {
            Table                 baseUi;
            Table                 baseData;
            Table                 ui;
            Table                 data;
            Table                 missing;
            Completeness          completeness;
            std::vector<Language> languages;
            std::string           current{ kBaseLanguage };
            std::string           gameLanguage;
        };

        State& GetState()
        {
            static State state;
            return state;
        }

        Table LoadTable(const std::string& a_code, std::string_view a_file)
        {
            Table table;
            auto  json = Json::Read(Paths::DataDir() / "lang" / a_code / a_file);
            if (!json || !json->is_object()) {
                return table;
            }
            for (const auto& [key, value] : json->items()) {
                if (value.is_string()) {
                    table.emplace(key, value.get<std::string>());
                }
            }
            return table;
        }

        std::string Trim(std::string a_text)
        {
            const auto first = a_text.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) {
                return {};
            }
            const auto last = a_text.find_last_not_of(" \t\r\n");
            return a_text.substr(first, last - first + 1);
        }

        std::string ReadGameLanguage()
        {
            auto dir = Paths::GameIniDir();
            if (!dir) {
                return {};
            }
            std::ifstream file(*dir / "Skyrim.ini");
            std::string   line;
            while (std::getline(file, line)) {
                const auto pos = line.find('=');
                if (pos == std::string::npos) {
                    continue;
                }
                if (_stricmp(Trim(line.substr(0, pos)).c_str(), "sLanguage") == 0) {
                    auto value = Trim(line.substr(pos + 1));
                    std::ranges::transform(value, value.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                    return value;
                }
            }
            return {};
        }

        std::string CodeForGameLanguage(std::string_view a_gameLanguage)
        {
            static constexpr std::array<std::pair<std::string_view, std::string_view>, 9> kMap{ {
                { "ENGLISH", "en" },
                { "CHINESE", "zh-CN" },
                { "FRENCH", "fr" },
                { "GERMAN", "de" },
                { "ITALIAN", "it" },
                { "JAPANESE", "ja" },
                { "POLISH", "pl" },
                { "RUSSIAN", "ru" },
                { "SPANISH", "es" },
            } };
            for (const auto& [game, code] : kMap) {
                if (game == a_gameLanguage) {
                    return std::string(code);
                }
            }
            return std::string(kBaseLanguage);
        }

        void LogKeys(std::string_view a_what, const std::vector<std::string>& a_keys)
        {
            constexpr std::size_t kMaxListed = 20;
            if (a_keys.empty()) {
                return;
            }
            std::string list;
            for (std::size_t i = 0; i < a_keys.size() && i < kMaxListed; ++i) {
                list += (i > 0 ? ", " : "") + a_keys[i];
            }
            if (a_keys.size() > kMaxListed) {
                list += std::format(", ... (+{})", a_keys.size() - kMaxListed);
            }
            logger::info("  {} ({}): {}", a_what, a_keys.size(), list);
        }

        // L10N-07: compare the active translation with the English base and its manifest with the plugin version.
        Completeness CheckCompleteness(const std::string& a_code, const State& a_state)
        {
            Completeness result;
            result.code = a_code;
            result.pluginVersion = SW_VERSION;
            result.isBase = a_code == kBaseLanguage;
            if (result.isBase) {
                return result;
            }
            result.ui = DiffKeys(a_state.baseUi, a_state.ui);
            result.data = DiffKeys(a_state.baseData, a_state.data);
            if (auto manifest = Json::Read(Paths::DataDir() / "lang" / a_code / "manifest.json"); manifest && manifest->is_object()) {
                if (const auto it = manifest->find("targetVersion"); it != manifest->end() && it->is_string()) {
                    result.targetVersion = it->get<std::string>();
                }
            }
            result.outdated = IsOutdated(result.targetVersion, result.pluginVersion);

            const bool complete = result.ui.missing.empty() && result.data.missing.empty() && !result.outdated;
            const auto summary = std::format("Translation {}: {} missing / {} extra interface strings, {} missing / {} extra data texts; targets version {} (plugin {})",
                a_code, result.MissingUi(), result.ExtraUi(), result.MissingData(), result.ExtraData(),
                result.targetVersion.empty() ? "unknown"s : result.targetVersion, result.pluginVersion);
            if (complete) {
                logger::info("{}", summary);
            } else {
                logger::warn("{}{}", summary, result.outdated ? " - outdated" : "");
            }
            LogKeys("missing interface strings", result.ui.missing);
            LogKeys("extra interface strings", result.ui.extra);
            LogKeys("missing data texts", result.data.missing);
            LogKeys("extra data texts (preset names are expected here)", result.data.extra);
            return result;
        }

        void DiscoverLanguages()
        {
            auto& state = GetState();
            state.languages.clear();

            std::error_code ec;
            for (const auto& entry : std::filesystem::directory_iterator(Paths::DataDir() / "lang", ec)) {
                if (!entry.is_directory(ec)) {
                    continue;
                }
                const auto code = entry.path().filename().string();
                const auto ui = LoadTable(code, "ui.json");
                if (ui.empty()) {
                    continue;
                }
                const auto it = ui.find("_language.name");
                state.languages.push_back({ code, it != ui.end() ? it->second : code });
            }
            std::ranges::sort(state.languages, {}, &Language::code);
        }
    }

    void Init()
    {
        auto& state = GetState();
        state.gameLanguage = ReadGameLanguage();
        state.baseUi = LoadTable(std::string(kBaseLanguage), "ui.json");
        state.baseData = LoadTable(std::string(kBaseLanguage), "data.json");
        DiscoverLanguages();

        logger::info("Game language: {}; base strings: {}; installed languages: {}",
            state.gameLanguage.empty() ? "unknown"s : state.gameLanguage,
            state.baseUi.size(),
            state.languages.size());
        for (const auto& language : state.languages) {
            logger::info("  - {} ({})", language.code, language.name);
        }
    }

    void Apply(const std::string& a_setting)
    {
        auto&       state = GetState();
        std::string code = a_setting == "auto" ? CodeForGameLanguage(state.gameLanguage) : a_setting;

        const bool installed = std::ranges::any_of(state.languages, [&](const Language& a_language) { return a_language.code == code; });
        if (!installed) {
            logger::info("Language {} is not installed, using {}", code, kBaseLanguage);
            code = kBaseLanguage;
        }

        state.current = code;
        state.ui = code == kBaseLanguage ? Table{} : LoadTable(code, "ui.json");
        state.data = code == kBaseLanguage ? Table{} : LoadTable(code, "data.json");
        logger::info("Interface language: {} ({} translated strings)", code, state.ui.size());
        state.completeness = CheckCompleteness(code, state);
    }

    const std::string& CurrentCode() { return GetState().current; }

    const std::string& GameLanguage() { return GetState().gameLanguage; }

    const std::vector<Language>& Available() { return GetState().languages; }

    const Completeness& CurrentCompleteness() { return GetState().completeness; }

    std::string LanguageName(const std::string& a_code)
    {
        for (const auto& language : GetState().languages) {
            if (language.code == a_code) {
                return language.name;
            }
        }
        return a_code;
    }

    const char* T(std::string_view a_key)
    {
        auto&             state = GetState();
        const std::string key(a_key);
        if (const auto it = state.ui.find(key); it != state.ui.end()) {
            return it->second.c_str();
        }
        if (const auto it = state.baseUi.find(key); it != state.baseUi.end()) {
            return it->second.c_str();
        }
        const auto [it, inserted] = state.missing.try_emplace(key, key);
        if (inserted) {
            logger::warn("Missing interface string: {}", key);
        }
        return it->second.c_str();
    }

    std::string Format(std::string_view a_key, std::initializer_list<std::pair<std::string_view, std::string>> a_args)
    {
        std::string text = T(a_key);
        for (const auto& [name, value] : a_args) {
            const std::string token = "{" + std::string(name) + "}";
            for (auto pos = text.find(token); pos != std::string::npos; pos = text.find(token, pos + value.size())) {
                text.replace(pos, token.size(), value);
            }
        }
        return text;
    }

    std::string Format(std::string_view a_key, const std::vector<std::pair<std::string, std::string>>& a_args)
    {
        std::string text = T(a_key);
        for (const auto& [name, value] : a_args) {
            const std::string token = "{" + name + "}";
            for (auto pos = text.find(token); pos != std::string::npos; pos = text.find(token, pos + value.size())) {
                text.replace(pos, token.size(), value);
            }
        }
        return text;
    }

    std::string Data(std::string_view a_key, std::string_view a_fallback)
    {
        auto&             state = GetState();
        const std::string key(a_key);
        if (const auto it = state.data.find(key); it != state.data.end()) {
            return it->second;
        }
        if (const auto it = state.baseData.find(key); it != state.baseData.end()) {
            return it->second;
        }
        return std::string(a_fallback);
    }

    std::string Label(std::string_view a_key, std::string_view a_id)
    {
        return std::format("{}##{}", T(a_key), a_id);
    }
}
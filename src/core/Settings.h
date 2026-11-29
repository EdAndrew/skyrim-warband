#pragma once

namespace SW
{
    // User settings. Defaults ship in Data/SKSE/Plugins/SkyrimWarband/settings.json;
    // changes made in game are saved to Documents/My Games/Skyrim Special Edition/SKSE/SkyrimWarband/settings.json.
    struct Settings
    {
        std::string language{ "auto" };  // "auto" (follow the game) or a language code such as "en" / "zh-CN"
        std::string rankScheme{ "A" };   // A = modern, B = Imperial Legion, C = Prussian
        bool        debugLog{ false };
        bool        devTools{ false };   // registers the Developer Tools page and runs spike helpers

        [[nodiscard]] static Settings& Get();

        void               Load();
        [[nodiscard]] bool Save() const;

    private:
        void Apply(const nlohmann::json& a_json);
    };
}
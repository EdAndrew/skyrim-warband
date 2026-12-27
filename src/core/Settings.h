#pragma once

#include <string>
#include <vector>

namespace SW
{
    // User settings. Defaults ship in Data/SKSE/Plugins/SkyrimWarband/settings.json;
    // changes made in game are saved to Documents/My Games/Skyrim Special Edition/SKSE/SkyrimWarband/settings.json.
    struct Settings
    {
        std::string language{ "auto" };  // "auto" (follow the game) or a language code such as "en" / "zh-CN"
        bool        debugLog{ false };
        bool        devTools{ false };   // registers the Developer Tools page and runs spike helpers
        int         helloChance{ 0 };    // unvoiced greetings: chance in percent (0 = off), written to GLOB SW_HelloChance
        bool        moveDistantMembers{ true };  // an order that changes a member's station moves her there at once when she is far away and not loaded
        std::vector<std::string> stationExempt;   // member ids whose AI belongs to their own mod (no station is applied)
        bool        advancedMode{ false };   // registers the Candidates page (cheat tool); takes effect after a restart
        bool        feeWaiver{ true };       // refund a paid follower's re-hire fee while she is in the warband
        bool        hideInternalAbilities{ true };   // member sheet: hide mods' internal controller perks / abilities

        [[nodiscard]] static Settings& Get();

        void               Load();
        [[nodiscard]] bool Save() const;

    private:
        void Apply(const nlohmann::json& a_json);
    };
}
#include "core/Settings.h"

#include "core/Json.h"
#include "core/Paths.h"

namespace SW
{
    Settings& Settings::Get()
    {
        static Settings instance;
        return instance;
    }

    void Settings::Apply(const nlohmann::json& a_json)
    {
        if (!a_json.is_object()) {
            return;
        }
        try {
            language = a_json.value("language", language);
            debugLog = a_json.value("debugLog", debugLog);
            devTools = a_json.value("devTools", devTools);
            helloChance = std::clamp(a_json.value("helloChance", helloChance), 0, 100);
            advancedMode = a_json.value("advancedMode", advancedMode);
            feeWaiver = a_json.value("feeWaiver", feeWaiver);
            hideInternalAbilities = a_json.value("hideInternalAbilities", hideInternalAbilities);
            moveDistantMembers = a_json.value("moveDistantMembers", moveDistantMembers);
            if (a_json.contains("stationExempt") && a_json["stationExempt"].is_array()) {
                stationExempt.clear();
                for (const auto& v : a_json["stationExempt"]) {
                    if (v.is_string()) stationExempt.push_back(v.get<std::string>());
                }
            }
        } catch (const std::exception& e) {
            logger::error("Invalid settings value: {}", e.what());
        }
    }

    void Settings::Load()
    {
        if (auto defaults = Json::Read(Paths::DataDir() / "settings.json")) {
            Apply(*defaults);
        }
        if (auto dir = Paths::UserDir()) {
            if (auto user = Json::Read(*dir / "settings.json")) {
                Apply(*user);
            }
        }
        logger::info("Settings: language={}, debugLog={}, devTools={}, helloChance={}, advancedMode={}, feeWaiver={}", language, debugLog,
            devTools, helloChance, advancedMode, feeWaiver);
    }

    bool Settings::Save() const
    {
        auto dir = Paths::UserDir();
        if (!dir) {
            return false;
        }
        const nlohmann::json json{
            { "language", language },
            { "debugLog", debugLog },
            { "devTools", devTools },
            { "helloChance", helloChance },
            { "advancedMode", advancedMode },
            { "feeWaiver", feeWaiver },
            { "hideInternalAbilities", hideInternalAbilities },
            { "moveDistantMembers", moveDistantMembers },
            { "stationExempt", stationExempt }
        };
        const bool ok = Json::Write(*dir / "settings.json", json);
        logger::info("Settings saved: {}", ok);
        return ok;
    }
}
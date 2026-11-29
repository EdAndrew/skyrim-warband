#include "Settings.h"

#include "Json.h"
#include "Paths.h"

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
            rankScheme = a_json.value("rankScheme", rankScheme);
            debugLog = a_json.value("debugLog", debugLog);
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
        logger::info("Settings: language={}, rankScheme={}, debugLog={}", language, rankScheme, debugLog);
    }

    bool Settings::Save() const
    {
        auto dir = Paths::UserDir();
        if (!dir) {
            return false;
        }
        const nlohmann::json json{
            { "language", language },
            { "rankScheme", rankScheme },
            { "debugLog", debugLog }
        };
        const bool ok = Json::Write(*dir / "settings.json", json);
        logger::info("Settings saved: {}", ok);
        return ok;
    }
}

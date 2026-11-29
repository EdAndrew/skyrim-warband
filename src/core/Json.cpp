#include "core/Json.h"

namespace SW::Json
{
    std::optional<nlohmann::json> Read(const std::filesystem::path& a_path)
    {
        std::ifstream file(a_path, std::ios::binary);
        if (!file) {
            return std::nullopt;
        }
        try {
            return nlohmann::json::parse(file, nullptr, true, true);
        } catch (const std::exception& e) {
            logger::error("Failed to parse {}: {}", a_path.string(), e.what());
            return std::nullopt;
        }
    }

    bool Write(const std::filesystem::path& a_path, const nlohmann::json& a_json)
    {
        std::error_code ec;
        std::filesystem::create_directories(a_path.parent_path(), ec);
        std::ofstream file(a_path, std::ios::binary | std::ios::trunc);
        if (!file) {
            logger::error("Failed to open {} for writing", a_path.string());
            return false;
        }
        file << a_json.dump(2) << '\n';
        return static_cast<bool>(file);
    }
}
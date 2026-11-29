#pragma once

namespace SW::Json
{
    // Reads a JSON file (comments allowed). Returns nullopt and logs on failure.
    [[nodiscard]] std::optional<nlohmann::json> Read(const std::filesystem::path& a_path);

    // Writes a JSON file, creating parent folders when needed.
    [[nodiscard]] bool Write(const std::filesystem::path& a_path, const nlohmann::json& a_json);
}

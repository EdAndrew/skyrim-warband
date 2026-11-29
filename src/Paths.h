#pragma once

namespace SW::Paths
{
    // Folder inside the (virtual) Data directory that ships with the mod.
    [[nodiscard]] inline std::filesystem::path DataDir()
    {
        return std::filesystem::path("Data") / "SKSE" / "Plugins" / "SkyrimWarband";
    }

    // Per-user folder next to the SKSE logs:
    // Documents/My Games/Skyrim Special Edition/SKSE/SkyrimWarband
    [[nodiscard]] std::optional<std::filesystem::path> UserDir();

    // Folder that holds Skyrim.ini / SkyrimPrefs.ini.
    [[nodiscard]] std::optional<std::filesystem::path> GameIniDir();
}

#include "core/Paths.h"

namespace SW::Paths
{
    std::optional<std::filesystem::path> UserDir()
    {
        auto dir = SKSE::log::log_directory();
        if (!dir) {
            return std::nullopt;
        }
        return *dir / "SkyrimWarband";
    }

    std::optional<std::filesystem::path> GameIniDir()
    {
        auto dir = SKSE::log::log_directory();
        if (!dir) {
            return std::nullopt;
        }
        return dir->parent_path();
    }
}
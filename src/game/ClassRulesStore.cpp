#include "game/ClassRulesStore.h"

#include <fstream>
#include <sstream>

#include "core/Paths.h"
#include "data/ClassRules.h"

namespace SW::Game::ClassRulesStore
{
    const Domain::ClassRules& Get()
    {
        static const Domain::ClassRules rules = [] {
            const auto path = Paths::DataDir() / "classes.json";
            std::ifstream file(path);
            if (file.good()) {
                std::stringstream text;
                text << file.rdbuf();
                std::string error;
                if (auto parsed = Data::ParseClassRules(text.str(), &error)) {
                    logger::info("Class rules: {} systems, {} lines, {} hybrids, {} tops, {} perk tags from {}", parsed->systems.size(),
                        parsed->lines.size(), parsed->hybrids.size(), parsed->tops.size(), parsed->perkTags.size(), path.string());
                    return std::move(*parsed);
                }
                logger::warn("Class rules: {} is not usable ({}), using the built-in rules", path.string(), error);
            } else {
                logger::info("Class rules: no {}, using the built-in rules", path.string());
            }
            return Data::DefaultClassRules();
        }();
        return rules;
    }
}

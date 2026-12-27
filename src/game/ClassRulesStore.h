#pragma once

#include "domain/ClassInference.h"

// The class inference rules: data/.../classes.json when it is present and valid, otherwise the copy
// compiled into the plugin. Loaded once (thread-safe); a broken file is logged and never fatal.
namespace SW::Game::ClassRulesStore
{
    [[nodiscard]] const Domain::ClassRules& Get();
}

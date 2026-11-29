#include "game/FormLookup.h"

namespace SW::Game
{
    bool IsPluginLoaded(std::string_view a_plugin)
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        return data && (data->LookupLoadedModByName(a_plugin) || data->LookupLoadedLightModByName(a_plugin));
    }

    RE::TESForm* LookupForm(const Domain::FormRef& a_ref, LookupError& a_error)
    {
        a_error = LookupError::None;
        if (!IsPluginLoaded(a_ref.plugin)) {
            a_error = LookupError::PluginNotLoaded;
            return nullptr;
        }
        auto* form = RE::TESDataHandler::GetSingleton()->LookupForm(a_ref.localId, a_ref.plugin);
        if (!form) {
            a_error = LookupError::FormNotFound;
        }
        return form;
    }

    std::string_view ToString(LookupError a_error)
    {
        switch (a_error) {
        case LookupError::None:
            return "ok";
        case LookupError::PluginNotLoaded:
            return "plugin not loaded";
        case LookupError::FormNotFound:
            return "form not found";
        case LookupError::WrongType:
            return "wrong form type";
        }
        return "unknown";
    }
}

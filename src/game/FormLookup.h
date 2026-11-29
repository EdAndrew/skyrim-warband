#pragma once

#include "domain/FormRef.h"

namespace SW::Game
{
    enum class LookupError
    {
        None,
        PluginNotLoaded,
        FormNotFound,
        WrongType
    };

    [[nodiscard]] bool IsPluginLoaded(std::string_view a_plugin);

    [[nodiscard]] RE::TESForm* LookupForm(const Domain::FormRef& a_ref, LookupError& a_error);

    template <class T>
    [[nodiscard]] T* Lookup(const Domain::FormRef& a_ref, LookupError& a_error)
    {
        auto* form = LookupForm(a_ref, a_error);
        if (!form) {
            return nullptr;
        }
        auto* typed = form->As<T>();
        if (!typed) {
            a_error = LookupError::WrongType;
        }
        return typed;
    }

    [[nodiscard]] std::string_view ToString(LookupError a_error);
}

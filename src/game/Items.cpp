#include "game/Items.h"

#include "core/Json.h"
#include "core/Paths.h"
#include "domain/FormRef.h"
#include "game/FormLookup.h"
#include "l10n/Localization.h"

namespace SW::Game::Items
{
    namespace
    {
        constexpr std::string_view kRegulationsBook = "SW_RegulationsBook";

        // Main thread. Looks a warband form up by EditorID through the generated forms map
        // ("plugin" + "forms": { EditorID: "0x000800" }), like Warband::OnDataLoaded does for factions.
        template <class T>
        T* ResolveByEditorId(std::string_view a_edid)
        {
            const auto forms = Json::Read(Paths::DataDir() / "esp_forms.json");
            if (!forms || !forms->contains("forms") || !(*forms)["forms"].is_object()) {
                logger::error("esp_forms.json is missing or has no forms map");
                return nullptr;
            }
            const std::string plugin = forms->value("plugin", std::string("SkyrimWarband.esp"));
            const auto&       map = (*forms)["forms"];
            const auto        it = map.find(std::string(a_edid));
            if (it == map.end() || !it->is_string()) {
                logger::error("esp_forms.json has no entry for {}", a_edid);
                return nullptr;
            }
            const auto ref = Domain::FormRef::Parse(plugin + "|" + it->get<std::string>());
            if (!ref) {
                logger::error("esp_forms.json: bad form id for {}", a_edid);
                return nullptr;
            }
            LookupError error{};
            auto*       form = Lookup<T>(*ref, error);
            if (!form) {
                logger::error("{}: {} ({})", a_edid, ref->ToString(), ToString(error));
            }
            return form;
        }
    }

    void GiveRegulationsBook()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* book = player ? ResolveByEditorId<RE::TESObjectBOOK>(kRegulationsBook) : nullptr;
            if (!player || !book) {
                RE::SendHUDMessage::ShowHUDMessage(L10n::T("notify.bookMissing"), nullptr, false);
                return;
            }
            player->AddObjectToContainer(book, nullptr, 1, nullptr);
            const char* name = book->GetName();
            logger::info("Gave one {} to the player", kRegulationsBook);
            RE::SendHUDMessage::ShowHUDMessage(L10n::Format("notify.bookTaken", { { "name", std::string(name ? name : "") } }).c_str(), nullptr, false);
        });
    }
}

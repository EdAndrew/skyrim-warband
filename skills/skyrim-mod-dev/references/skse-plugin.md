# SKSE plugin with CommonLibSSE-NG

## Contents
1. Entry point and lifecycle
2. Threads
3. Forms and lookups
4. Factions: actor level vs base form level
5. Logging, settings and paths
6. Layering and tests
7. Verified API notes

## 1. Entry point and lifecycle

~~~cpp
SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse);                       // sets up logging to <Documents>/My Games/Skyrim Special Edition/SKSE/<Name>.log
    Settings::Get().Load();
    L10n::Init();
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    UI::Register();                           // SMF pages can be registered at load
    return true;
}
void OnMessage(SKSE::MessagingInterface::Message* m)
{
    switch (m->type) {
    case SKSE::MessagingInterface::kDataLoaded:   /* all plugins loaded: resolve forms, inject, health checks */ break;
    case SKSE::MessagingInterface::kPostLoadGame: /* save loaded: re-apply runtime changes */ break;
    case SKSE::MessagingInterface::kNewGame:      /* new game: same as post load */ break;
    }
}
~~~
- add_commonlibsse_plugin generates the SKSEPluginInfo (version, name, address-library compatibility). Do not write SKSEPluginVersion by hand.
- Version resource: configure a version.rc.in with PROJECT_VERSION.

## 2. Threads

| Thread | May do | Must not |
|---|---|---|
| Main thread (messaging callbacks, TaskInterface tasks) | Read/write game objects, build snapshots | Call SMF draw functions |
| SMF render thread (page callbacks) | Draw, read snapshots, change UI state | Call RE functions that touch game state |

Pattern: UI calls SKSE::GetTaskInterface()->AddTask([...]{ ... }); the task writes a result under a mutex or publishes std::shared_ptr<const Snapshot> with std::atomic_store; the UI reads with std::atomic_load. Throttle refresh requests (e.g. 500 ms) while the panel is open.

## 3. Forms and lookups

- Identify forms as "Plugin.esp|0xLOCALID" (load-order independent). Parse into {plugin, localId}.
- RE::TESDataHandler::GetSingleton()->LookupForm<T>(localId, plugin) resolves the runtime form.
- Distinguish "plugin not loaded" (LookupLoadedModByName / LookupLoadedLightModByName both null) from "form not found" and "wrong type" - users mostly hit the first.
- Loaded actors: RE::ProcessLists::GetSingleton()->ForEachHighActor(...) and compare actor->GetActorBase() with the TESNPC.
- Useful: Actor::IsPlayerTeammate, Actor::IsDead, TESObjectREFR::GetCurrentLocation, TESForm::GetFile(0)->GetFilename(), GetLocalFormID.

## 4. Factions

| | Actor::AddToFaction (actor level) | TESNPC::factions (base form level) |
|---|---|---|
| Scope | Only the loaded reference | All instances, also unloaded NPCs |
| Persistence | Stored in the save | Not stored; overwritten when a save loads |
| Uninstall | Leaves dead references in the save | Clean |
| Use | Fallback | Preferred; re-inject on kDataLoaded + kPostLoadGame + kNewGame |

Base form injection: iterate npc->factions (BSTArray<RE::FACTION_RANK>{faction, rank}), update rank or push_back; remove with erase. Make it idempotent (remove own factions, then add). Check npc->baseTemplateForm + actorData.templateUseFlags kFactions for template-inheriting NPCs (verified working for a templated follower anyway).

GetInFaction / GetFactionRank dialogue conditions see both kinds.

## 5. Logging, settings and paths

- SKSE::log::log_directory() = Documents/My Games/Skyrim Special Edition/SKSE. Put user-writable settings in a subfolder there, never in the MO2 virtual Data folder.
- Ship defaults in Data/SKSE/Plugins/<Mod>/; overlay user settings on top.
- Log every load phase with counts ("14 factions resolved", "12 NPC base forms updated") - this is the agent's main evidence. Logs in English only.
- Game language: read sLanguage from Skyrim.ini next to the log directory's parent.

## 6. Layering and tests

src/core (entry, settings, JSON, paths) · src/l10n · src/domain (pure C++: types, validation, rules) · src/data (JSON -> domain) · src/game (CommonLib adapters) · src/ui (SMF). Domain + data compile into a separate Catch2 executable with no game dependency; test validation rules and the shipped default data files.

Validation must never crash the game: drop or repair bad records, collect issues (code, where, message), log them and show a counter in the UI.

## 7. Verified API notes (CommonLibSSE-NG 16.13)

- SKSE::InitInfo has log, logLevel, logName, trampoline fields.
- BSContainer::ForEachResult::kContinue / kStop for ForEachHighActor callbacks.
- TESActorBaseData: actorData.templateUseFlags (EnumSet<TEMPLATE_USE_FLAG>), baseTemplateForm, factions.
- MSVC: write /utf-8 (Chinese text in sources/tests), /Zc:preprocessor, /permissive-.

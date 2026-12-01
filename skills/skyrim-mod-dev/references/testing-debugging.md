# Testing, debugging and MO2

## Verification loop
1. Agent: build (unit tests run) -> auto deploy to MO2 mods.
2. Human: fully exit and restart the game (DLL and plugins load only at startup), load a save, press F12 for Steam screenshots, say "done".
3. Agent: read the newest screenshots from steam/userdata/<id>/760/remote/489830/screenshots, the plugin log, skse64.log; decide; iterate.
Keep a written acceptance checklist with numbered items (expected result per item) so the human can report "B3 fails".

## Evidence sources
| Source | Path | Use |
|---|---|---|
| Plugin log | Documents/My Games/Skyrim Special Edition/SKSE/<Plugin>.log | Phase results, counts, validation issues |
| skse64.log | same folder | "loaded correctly" or reason for rejection (version, missing address library) |
| Crash logs | same folder, crash-*.log (CrashLogger) | Probable call stack and "POSSIBLE RELEVANT OBJECTS" (e.g. BookMenu* points at a book record problem); no log after a hang means a freeze, not a crash |
| SMF log | SKSEMenuFramework.log | UI framework init |
| Steam logs | steam/logs/content_log.txt, gameprocess_log.txt, console_log.txt | Update history, which exe ran, install scripts executed |
| MO2 | profiles/<name>/modlist.txt, plugins.txt, loadorder.txt; logs/usvfs-*.log | Enabled state, priority, virtualized processes |
| Generated / third-party files | scripts/esp_dump.py, scripts/strings_tool.py | Content truth |

## MO2 rules
- Left pane: higher Priority (lower in list) overwrites lower for the same file. modlist.txt is reversed (first line = highest priority); "+" enabled, "-" disabled.
- Right pane: plugins.txt "*" = active. A plugin that exists but lacks "*" is not loaded (classic "form not found").
- Do not edit MO2 profile files while MO2 runs - it rewrites them on exit. Ask the user to toggle in the GUI, or close MO2 first.
- Executables: point CK at ckpe_loader.exe; set "Create files in mod instead of overwrite" to a dev mod; new files otherwise go to overwrite.
- Old/duplicate DLLs inside bundled mods (e.g. an old PapyrusUtil inside Campfire) win if their mod has higher priority - check Information -> Conflicts.

## Common pitfalls
| Symptom | Cause |
|---|---|
| SKSE plugin "disabled, incompatible with version" | Built for another runtime (check with scripts/skse_dll_info.py) |
| Game windowed / settings reset after using CK | CK launched from Steam ran install script |
| Freeze when alt-tabbing back | Windowed mode + display tweaks; restore borderless fullscreen |
| Form not found | Plugin not active, wrong local ID, or ESL range vs actual IDs |
| Runtime form id looks wrong (FE03F910 instead of 01000910) | ESL plugins load as FE + light-plugin index (3 hex digits) + local id; that is SW_StationPack_00 (local 0x910) | Compare local ids, not full runtime ids |
| Sandboxing follower stands outside her station | Station marker inside a locked or private interior (inn room, owned house) | Put stations in public places, camps or player homes |
| Alias-location package does nothing (actor idles in place) | PACK without QNAM owner quest | Always write QNAM for packages whose location is an alias |
| Dialogue option missing | Quest not running, no SEQ, condition faction not on NPC, faction injected only before save load |
| All speakers say the same line | INFO PNAM chain missing |
| UI shows Chinese as boxes | SMF EnableChinese off |
| Data change not visible in game | Deploy only ran on DLL relink; game not restarted; dev mod with same plugin still active |
| Write tool "succeeded" but file unchanged (agent side) | Some agent tools require reading an existing file before overwriting; grep the result after writing |

## Unit tests
Catch2 target for domain + data layers; include a test that loads the shipped default data and asserts zero validation errors and key expectations (e.g. specific rank-fit results). Run it after every build.
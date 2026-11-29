# Toolchain

## Contents
1. Game runtime and version policy
2. C++ toolchain (MSVC, CMake, vcpkg, CommonLibSSE-NG, CLion)
3. Data tools (Creation Kit + CKPE, SSEEdit, xTranslator, Spriggit)
4. Agent sandbox workarounds
5. Steam / launcher pitfalls

## 1. Game runtime and version policy

| Runtime | Notes |
|---|---|
| 1.5.97 | Old SE; large legacy mod base |
| 1.6.640 | Popular AE "downgrade" target |
| 1.6.1170 | Last 1.6; SKSE 2.2.6; most current mods support it. Used by the reference machine |
| 1.7.x (2025+) | New Bethesda patches; SKSE plugins need rebuilds; many mods not ready |

- Read the exe version: right-click properties, or parse VS_VERSION_INFO of SkyrimSE.exe.
- Address Library for SKSE Plugins (all-in-one) is required by version-independent DLLs.
- Plugins built with CommonLibSSE-NG + address library + ENABLE_SKYRIM_SE/AE are version independent across SE/AE; verify with scripts/skse_dll_info.py (ind bit 1 = address library).
- Downgrading: Steam depot download or a downgrade patcher; then make appmanifest_489830.acf read-only and set Steam updates to "only on launch" to stop silent upgrades.

## 2. C++ toolchain

| Component | Version used | Notes |
|---|---|---|
| Visual Studio Build Tools | 2026 (MSVC 19.52, toolset 14.52), Windows SDK 10.0.26100 | "Desktop development with C++" workload; includes CMake and Ninja |
| IDE | CLion (toolchain: Visual Studio, amd64) | IntelliJ IDEA has no C++ support |
| vcpkg | git clone + bootstrap | env VCPKG_ROOT |
| CommonLibSSE-NG | alandtse/CommonLibVR, branch ng | env COMMONLIB_SSE_FOLDER; init only needed submodules (openvr shallow) |
| Deploy | env SKYRIM_MODS_FOLDER = MO2 mods folder | CMake copies output there |

Project setup (see assets/skse-plugin-template):
- add_subdirectory(COMMONLIB_SSE_FOLDER) then include CommonLibSSE.cmake and call add_commonlibsse_plugin(target AUTHOR ... SOURCES ...).
- vcpkg.json must contain every dependency CommonLib's CMake finds: directxmath, directxtk, fmt, nlohmann-json, rapidcsv, spdlog (+ catch2 for tests). Missing rapidcsv gives "RAPIDCSV_INCLUDE_DIRS NOTFOUND".
- Triplet x64-windows-static, CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded$<$<CONFIG:Debug>:Debug>.
- CMake presets: debug and release (RelWithDebInfo keeps PDBs for crash logs).
- First build compiles CommonLib (~500 objects) and vcpkg ports; later builds take minutes.
- Validate the toolchain by building QTR-Modding/SKSE-Menu-Framework-3-Example first and loading it in game.

## 3. Data tools

| Tool | Use | Notes |
|---|---|---|
| Creation Kit (Steam app 1946180) | Specimens of new record types; visual work (cells, navmesh, scenes) | Must match the game runtime: CK 1.7.99 is downgraded to 1.6.1378.1 for game 1.6.1170 (Nexus 190110 "CK Downgrade Patcher", not 67096) |
| CKPE (Creation Kit Platform Extended) | Stability, warning list window, bUseArchives fix | Start through ckpe_loader.exe from MO2; do not leave its winhttp.dll in the game root |
| CreationKitCustom.ini | bUseArchives=1, SArchiveList with vanilla BSAs | Otherwise the render window shows only navmesh |
| SSEEdit (xEdit) 4.1.5f | Inspect/clean plugins; "Create SEQ File"; Localization -> Localize plugin | Generator now covers SEQ and localization |
| xTranslator | Translate localized plugins to STRINGS | Replaced by the generator's zh field for own plugins; still useful for third-party mods |
| Spriggit | Text serialization of plugins for git | Optional when the plugin source is already JSON |

CK save dialog only accepts the (virtual) Data folder. With MO2, set the executable's "Create files in mod instead of overwrite" to a dev mod.

## 4. Agent sandbox workarounds (WorkBuddy-like environments)

Symptoms: vcvars cannot find the SDK (registry access denied), downloads fail through the default proxy, FetchContent git clones fail.

Fix with a wrapper .bat (see references/environment-example.md):
1. call vcvars64.bat, then set WindowsSdkDir, WindowsSDKVersion, UCRT paths, INCLUDE, LIB, LIBPATH, PATH manually.
2. set HTTP(S)_PROXY to the working local proxy; VCPKG_KEEP_ENV_VARS to pass them through.
3. Overlay triplet with set(VCPKG_LOAD_VCVARS_ENV OFF) via -DVCPKG_OVERLAY_TRIPLETS=<dir> (keep it outside the repo; never commit it).
4. Pre-fetched sources: -DFETCHCONTENT_SOURCE_DIR_HDE64=<dir> (CommonLib's patch-safety dependency from minhook).
5. Run long builds in the background and poll; parse the log for "error C", "error LNK", "FAILED:".
6. For git push use the system Git with its credential manager and the proxy (-c http.proxy=...).

## 5. Steam / launcher pitfalls

- Launching CK from the Steam library ran the game install script, which copied the default SkyrimPrefs.ini (windowed 1080p) over the user's file. Keep SkyrimPrefs.ini.baked as restore source.
- Steam's overlay works when started via MO2 -> SKSE; F12 screenshots land in steam/userdata/<id>/760/remote/489830/screenshots.

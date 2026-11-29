# SKSE plugin template

1. Copy this folder, rename MyMod / "My Mod" in CMakeLists.txt and Plugin.cpp, and the data/SKSE/Plugins/MyMod folder.
2. Copy SKSEMenuFramework.h into include/ (or remove the SMF code).
3. Environment: VCPKG_ROOT, COMMONLIB_SSE_FOLDER (alandtse/CommonLibVR, ng), optional SKYRIM_MODS_FOLDER (<MO2>/mods).
4. cmake --preset release && cmake --build build/release  (CLion: Visual Studio toolchain amd64, select a preset).
5. Optional plugin generation: copy assets/esp-generator/build_esp.py to tools/esp/ and write esp/plugin.json.
6. Enable the deployed mod in MO2 (left pane) and its plugin (right pane), start via SKSE, press F1.

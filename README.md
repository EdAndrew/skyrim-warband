# Skyrim Warband

An SKSE plugin for Skyrim Special Edition / Anniversary Edition that organises your followers into a **warband** — the *Prussia* — with units, posts, ranks, regulations and in-character dialogue.

> Status: **project skeleton (v0.0.1)**. The organisation chart, roster and dialogue arrive in v0.1. See `docs/` for the requirements and the project plan.

## Features (planned for v0.1)

- Organisation chart and roster in the SKSE Menu Framework panel (F1).
- Separate post system and rank system, loaded from local JSON files.
- A warband dialogue topic in which members introduce their post.
- English base text, with a separate Simplified Chinese translation mod.

## Requirements

| Requirement | Notes |
|---|---|
| Skyrim SE/AE 1.6.1170 | 1.7.x support is planned before v1.0 |
| SKSE64 | 2.2.6 or newer for 1.6.1170 |
| Address Library for SKSE Plugins | All-in-one package |
| SKSE Menu Framework | 3.x |
| Fuz Ro D-oh | Needed for unvoiced dialogue (from v0.1) |

## Building

Tools: Visual Studio Build Tools (MSVC, Windows SDK), CMake 3.25+, Ninja, vcpkg, CLion or Visual Studio.

Environment variables:

| Variable | Value |
|---|---|
| `VCPKG_ROOT` | vcpkg checkout |
| `COMMONLIB_SSE_FOLDER` | CommonLibSSE-NG checkout (`alandtse/CommonLibVR`, branch `ng`) |
| `SKYRIM_MODS_FOLDER` | Optional. MO2 `mods` folder; builds are copied into `Skyrim Warband` and `Skyrim Warband - Simplified Chinese` |

```bat
cmake --preset release
cmake --build build/release
```

In CLion, select the Visual Studio toolchain (amd64) and the `release` or `debug` CMake preset.

## Repository layout

```
include/        PCH.h, SKSEMenuFramework.h (third-party header)
src/            plugin sources
data/           files shipped with the main mod (English base)
localization/   translation mods (zh-CN, ...)
esp-src/        Spriggit text export of SkyrimWarband.esp (from v0.1)
docs/           requirements, project plan, research (Chinese)
```

## Localization

English is the base language. Other languages are separate mods that add
`Data/SKSE/Plugins/SkyrimWarband/lang/<code>/`. See `localization/README.md`.

## Credits

- [CommonLibSSE-NG](https://github.com/alandtse/CommonLibVR) (MIT)
- [SKSE Menu Framework](https://github.com/QTR-Modding/SKSE-Menu-Framework-3) by Thiago099 / QTR-Modding — header in `include/SKSEMenuFramework.h`
- [nlohmann/json](https://github.com/nlohmann/json), [spdlog](https://github.com/gabime/spdlog)

## License

To be decided.

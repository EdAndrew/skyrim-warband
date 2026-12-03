cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED ENV{COMMONLIB_SSE_FOLDER})
    message(FATAL_ERROR "Set COMMONLIB_SSE_FOLDER to a CommonLibSSE-NG checkout (alandtse/CommonLibVR, ng branch).")
endif()

project(SkyrimWarband VERSION 0.31.0 LANGUAGES CXX RC)

set(AUTHOR_NAME "EdAndrew")
set(BEAUTIFUL_NAME "Skyrim Warband")
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)

# ---------------------------------------------------------------- CommonLibSSE-NG
set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)

add_subdirectory("$ENV{COMMONLIB_SSE_FOLDER}" "${CMAKE_CURRENT_BINARY_DIR}/_deps/clib-build")
get_target_property(COMMONLIB_SRC_DIR CommonLibSSE SOURCE_DIR)
include("${COMMONLIB_SRC_DIR}/cmake/CommonLibSSE.cmake")

find_package(nlohmann_json CONFIG REQUIRED)

# ---------------------------------------------------------------- Plugin
file(GLOB_RECURSE SW_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")
file(GLOB_RECURSE SW_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)

add_commonlibsse_plugin(
    ${PROJECT_NAME}
    AUTHOR "${AUTHOR_NAME}"
    SOURCES ${SW_HEADERS} ${SW_SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
)

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_precompile_headers(${PROJECT_NAME} PRIVATE include/PCH.h)
target_include_directories(${PROJECT_NAME} PRIVATE include src)
target_link_libraries(${PROJECT_NAME} PRIVATE nlohmann_json::nlohmann_json)
target_compile_definitions(${PROJECT_NAME} PRIVATE SW_VERSION="${PROJECT_VERSION}")

# ---------------------------------------------------------------- Unit tests (domain layer, no game dependency)
option(SW_BUILD_TESTS "Build the domain unit tests" ON)
if(SW_BUILD_TESTS)
    find_package(Catch2 3 CONFIG REQUIRED)
    file(GLOB_RECURSE SW_DOMAIN_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/domain/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/data/*.cpp")
    file(GLOB_RECURSE SW_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
    add_executable(SkyrimWarbandTests ${SW_TEST_SOURCES} ${SW_DOMAIN_SOURCES})
    target_compile_features(SkyrimWarbandTests PRIVATE cxx_std_23)
    target_include_directories(SkyrimWarbandTests PRIVATE src tests)
    target_compile_definitions(SkyrimWarbandTests PRIVATE SW_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_options(SkyrimWarbandTests PRIVATE /utf-8)
    target_link_libraries(SkyrimWarbandTests PRIVATE Catch2::Catch2WithMain nlohmann_json::nlohmann_json)
    set_target_properties(SkyrimWarbandTests PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF)
endif()

# ---------------------------------------------------------------- Deploy to Mod Organizer 2
# Set SKYRIM_MODS_FOLDER (for example E:\games\mo2\mods) to copy the build into two MO2 mods:
#   "Skyrim Warband"                      main mod (DLL + English data)
#   "Skyrim Warband - Simplified Chinese" translation mod (resources only)
if(DEFINED ENV{SKYRIM_MODS_FOLDER} AND IS_DIRECTORY "$ENV{SKYRIM_MODS_FOLDER}")
    set(SW_MOD_DIR "$ENV{SKYRIM_MODS_FOLDER}/${BEAUTIFUL_NAME}")
    set(SW_L10N_DIR "$ENV{SKYRIM_MODS_FOLDER}/${BEAUTIFUL_NAME} - Simplified Chinese")
    message(STATUS "Deploy main mod to: ${SW_MOD_DIR}")
    message(STATUS "Deploy zh-CN translation mod to: ${SW_L10N_DIR}")

    # Runs on every build (not only when the DLL relinks), so data, text and ESP changes are deployed too.
    add_custom_target(SkyrimWarbandDeploy ALL)
    add_dependencies(SkyrimWarbandDeploy ${PROJECT_NAME})

    add_custom_command(
        TARGET SkyrimWarbandDeploy POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${SW_MOD_DIR}/SKSE/Plugins"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "${SW_MOD_DIR}/SKSE/Plugins/"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/data" "${SW_MOD_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/localization/zh-CN" "${SW_L10N_DIR}"
        VERBATIM
    )

    # SkyrimWarband.esp + SEQ + STRINGS, generated from esp/src/plugin.json by tools/esp/build_esp.py
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_custom_command(
            TARGET SkyrimWarbandDeploy POST_BUILD
            # the report dialogue in plugin.json is generated: fail the build when it is out of date
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/esp/gen_report_dialogue.py" --check
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/esp/build_esp.py" "${CMAKE_CURRENT_SOURCE_DIR}/esp/src/plugin.json"
                    --out "${CMAKE_CURRENT_BINARY_DIR}/esp" --l10n-out "${CMAKE_CURRENT_BINARY_DIR}/esp-l10n"
                    --forms "${CMAKE_CURRENT_BINARY_DIR}/esp_forms.json"
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_BINARY_DIR}/esp" "${SW_MOD_DIR}"
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_BINARY_DIR}/esp-l10n/zh" "${SW_L10N_DIR}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_BINARY_DIR}/esp_forms.json" "${SW_MOD_DIR}/SKSE/Plugins/SkyrimWarband/esp_forms.json"
            VERBATIM
        )
    else()
        message(WARNING "Python 3 not found: SkyrimWarband.esp will not be generated")
    endif()

    if(CMAKE_BUILD_TYPE MATCHES "Debug|RelWithDebInfo")
        add_custom_command(
            TARGET SkyrimWarbandDeploy POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_PDB_FILE:${PROJECT_NAME}>" "${SW_MOD_DIR}/SKSE/Plugins/"
            VERBATIM
        )
    endif()
endif()
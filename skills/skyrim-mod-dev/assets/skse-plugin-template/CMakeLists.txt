cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED ENV{COMMONLIB_SSE_FOLDER})
    message(FATAL_ERROR "Set COMMONLIB_SSE_FOLDER to a CommonLibSSE-NG checkout (alandtse/CommonLibVR, ng branch).")
endif()

# TODO: rename MyMod / "My Mod"
project(MyMod VERSION 0.1.0 LANGUAGES CXX RC)
set(AUTHOR_NAME "Author")
set(BEAUTIFUL_NAME "My Mod")
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)

# ---------------------------------------------------------------- CommonLibSSE-NG (SE + AE, address library)
set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("$ENV{COMMONLIB_SSE_FOLDER}" "${CMAKE_CURRENT_BINARY_DIR}/_deps/clib-build")
get_target_property(COMMONLIB_SRC_DIR CommonLibSSE SOURCE_DIR)
include("${COMMONLIB_SRC_DIR}/cmake/CommonLibSSE.cmake")
find_package(nlohmann_json CONFIG REQUIRED)

# ---------------------------------------------------------------- Plugin
file(GLOB_RECURSE MOD_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")
file(GLOB_RECURSE MOD_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)
add_commonlibsse_plugin(${PROJECT_NAME} AUTHOR "${AUTHOR_NAME}" SOURCES ${MOD_HEADERS} ${MOD_SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_precompile_headers(${PROJECT_NAME} PRIVATE include/PCH.h)
target_include_directories(${PROJECT_NAME} PRIVATE include src)
target_link_libraries(${PROJECT_NAME} PRIVATE nlohmann_json::nlohmann_json)
target_compile_definitions(${PROJECT_NAME} PRIVATE MOD_VERSION="${PROJECT_VERSION}")

# ---------------------------------------------------------------- Unit tests (game-independent code in src/domain)
option(MOD_BUILD_TESTS "Build unit tests" ON)
if(MOD_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    find_package(Catch2 3 CONFIG REQUIRED)
    file(GLOB_RECURSE DOMAIN_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/domain/*.cpp")
    file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
    add_executable(${PROJECT_NAME}Tests ${TEST_SOURCES} ${DOMAIN_SOURCES})
    target_compile_features(${PROJECT_NAME}Tests PRIVATE cxx_std_23)
    target_include_directories(${PROJECT_NAME}Tests PRIVATE src tests)
    target_compile_options(${PROJECT_NAME}Tests PRIVATE /utf-8)
    target_link_libraries(${PROJECT_NAME}Tests PRIVATE Catch2::Catch2WithMain nlohmann_json::nlohmann_json)
    set_target_properties(${PROJECT_NAME}Tests PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF)
endif()

# ---------------------------------------------------------------- Deploy to MO2 (SKYRIM_MODS_FOLDER = <MO2>/mods)
if(DEFINED ENV{SKYRIM_MODS_FOLDER} AND IS_DIRECTORY "$ENV{SKYRIM_MODS_FOLDER}")
    set(MOD_DIR "$ENV{SKYRIM_MODS_FOLDER}/${BEAUTIFUL_NAME}")
    # Always-run target: data-only changes deploy even when the DLL does not relink.
    add_custom_target(Deploy ALL)
    add_dependencies(Deploy ${PROJECT_NAME})
    add_custom_command(TARGET Deploy POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${MOD_DIR}/SKSE/Plugins"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "$<TARGET_PDB_FILE:${PROJECT_NAME}>" "${MOD_DIR}/SKSE/Plugins/"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/data" "${MOD_DIR}"
        VERBATIM)
    # Optional: generate the ESP from esp/plugin.json (copy assets/esp-generator/build_esp.py to tools/esp/)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/esp/plugin.json")
        add_custom_command(TARGET Deploy POST_BUILD
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/esp/build_esp.py" "${CMAKE_CURRENT_SOURCE_DIR}/esp/plugin.json"
                    --out "${CMAKE_CURRENT_BINARY_DIR}/esp" --l10n-out "${CMAKE_CURRENT_BINARY_DIR}/esp-l10n"
                    --forms "${CMAKE_CURRENT_BINARY_DIR}/esp_forms.json"
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_BINARY_DIR}/esp" "${MOD_DIR}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_BINARY_DIR}/esp_forms.json" "${MOD_DIR}/SKSE/Plugins/${PROJECT_NAME}/esp_forms.json"
            VERBATIM)
    endif()
endif()

#pragma once

#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>

#include "data/Loader.h"
#include "data/StateCodec.h"

namespace SW::Tests
{
    // Repository root, passed by CMake.
    inline std::filesystem::path DataDir()
    {
        return std::filesystem::path(SW_SOURCE_DIR) / "data" / "SKSE" / "Plugins" / "SkyrimWarband";
    }

    // A small valid configuration that tests can modify.
    struct Fixture
    {
        nlohmann::json ladder = nlohmann::json::parse(R"({ "ranks": [
            { "code": "R1", "level": 1, "category": "enlisted" },
            { "code": "R7", "level": 7, "category": "companyOfficer" },
            { "code": "R8", "level": 8, "category": "companyOfficer" },
            { "code": "R9", "level": 9, "category": "fieldOfficer" },
            { "code": "R11", "level": 11, "category": "fieldOfficer" } ] })");
        nlohmann::json members = nlohmann::json::parse(R"({ "members": [
            { "id": "a", "name": "A", "joined": "4E201-01-01" },
            { "id": "b", "name": "B", "joined": "4E201-02-01" },
            { "id": "c", "name": "C", "joined": "4E201-03-01" } ] })");
        nlohmann::json units = nlohmann::json::parse(R"({ "units": [
            { "id": "hq", "name": "HQ", "kind": "command", "parent": "" },
            { "id": "dept", "name": "Dept", "kind": "department", "parent": "hq" } ] })");
        nlohmann::json posts = nlohmann::json::parse(R"({ "posts": [
            { "id": "dept.head", "unit": "dept", "name": "Director", "grade": "department", "rankRange": ["R9", "R11"], "chief": true },
            { "id": "dept.clerk", "unit": "dept", "name": "Clerk", "grade": "soldier", "rankRange": ["R1", "R7"] } ] })");
        nlohmann::json assignments = nlohmann::json::parse(R"({ "assignments": [
            { "member": "a", "post": "dept.head", "mode": "acting" },
            { "member": "b", "post": "dept.clerk" } ] })");
        nlohmann::json grants = nlohmann::json::parse(R"({ "grants": [
            { "member": "a", "rank": "R8" },
            { "member": "b", "rank": "R8" } ] })");

        Domain::Roster Build(Domain::ValidationReport& a_report)
        {
            return Data::Build({ &ladder, &members, &units, &posts, &assignments, &grants }, a_report);
        }
    };
}
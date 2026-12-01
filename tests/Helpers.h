#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "data/Loader.h"
#include "data/PlanImport.h"
#include "data/StateCodec.h"

namespace SW::Tests
{
    inline std::filesystem::path DataDir()
    {
        return std::filesystem::path(SW_SOURCE_DIR) / "data" / "SKSE" / "Plugins" / "SkyrimWarband";
    }

    inline std::filesystem::path SourceDir() { return std::filesystem::path(SW_SOURCE_DIR); }

    // plans/prussia.json: the author's own staffing (25 planned members) on the generic structure.
    inline Domain::Plan Prussia()
    {
        Domain::ValidationReport report;
        auto                     plan = Data::ReadPlan(SourceDir() / "plans" / "prussia.json", report);
        if (!plan || !report.issues.empty()) {
            throw std::runtime_error("plans/prussia.json could not be read");
        }
        return *plan;
    }

    inline std::vector<Domain::PlanMember> LegacyMembers()
    {
        Domain::ValidationReport report;
        return Data::LoadLegacyMembers(DataDir() / "presets" / "legacy-0.2" / "members.json", report);
    }

    // A small valid configuration that tests can modify.
    struct Fixture
    {
        nlohmann::json ladder = nlohmann::json::parse(R"({ "ranks": [
            { "code": "R1", "level": 1, "category": "enlisted" },
            { "code": "R7", "level": 7, "category": "companyOfficer" },
            { "code": "R8", "level": 8, "category": "companyOfficer" },
            { "code": "R9", "level": 9, "category": "fieldOfficer" },
            { "code": "R13", "level": 13, "category": "supreme" } ] })");
        nlohmann::json members = nlohmann::json::parse(R"({ "members": [
            { "id": "a", "name": "A", "joined": "4E201-01-01" },
            { "id": "b", "name": "B", "joined": "4E201-02-01" },
            { "id": "c", "name": "C", "joined": "4E201-03-01" },
            { "id": "d", "name": "D", "status": "designate" } ] })");
        nlohmann::json units = nlohmann::json::parse(R"({ "units": [
            { "id": "hq", "name": "HQ", "kind": "command", "parent": "" },
            { "id": "dept", "name": "Dept", "kind": "department", "parent": "hq" } ] })");
        nlohmann::json posts = nlohmann::json::parse(R"({ "posts": [
            { "id": "dept.head", "num": 1, "unit": "dept", "name": "Director", "grade": "department", "chief": true },
            { "id": "dept.clerk", "num": 2, "unit": "dept", "name": "Clerk", "grade": "soldier" },
            { "id": "dept.scout", "num": 3, "unit": "dept", "name": "Scout", "grade": "soldier" } ] })");
        nlohmann::json assignments = nlohmann::json::parse(R"({ "assignments": [
            { "member": "a", "post": "dept.head" },
            { "member": "b", "post": "dept.clerk" },
            { "member": "d", "post": "dept.scout" } ] })");
        nlohmann::json grants = nlohmann::json::parse(R"({ "grants": [
            { "member": "a", "rank": "R8" },
            { "member": "b", "rank": "R8" } ] })");

        Domain::Roster Build(Domain::ValidationReport& a_report)
        {
            return Data::Build({ &ladder, &members, &units, &posts, &assignments, &grants }, a_report);
        }
    };
}
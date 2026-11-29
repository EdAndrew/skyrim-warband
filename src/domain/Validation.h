#pragma once

#include <string>
#include <vector>

#include "domain/Types.h"

namespace SW::Domain
{
    enum class Severity { Info, Warning, Error };

    struct Issue
    {
        Severity    severity{ Severity::Error };
        std::string code;     // V01..V12, see docs/06 section 5.3
        std::string where;    // file or record, e.g. "posts.json" / "assignment sofia -> intel.head"
        std::string message;  // English, for the log
    };

    struct ValidationReport
    {
        std::vector<Issue> issues;

        void Add(Severity a_severity, std::string a_code, std::string a_where, std::string a_message);

        [[nodiscard]] int  Count(Severity a_severity) const;
        [[nodiscard]] bool Has(std::string_view a_code) const;
    };

    // Checks references and consistency, repairs or drops invalid records (never throws)
    // and rebuilds the roster indexes.
    void Validate(Roster& a_roster, ValidationReport& a_report);
}

#pragma once

#include <string>

namespace SW::UI::Pages
{
    void __stdcall OrgTree();
    void __stdcall Roster();
    void __stdcall Orders();
    void __stdcall Candidates();
    void __stdcall Stations();   // v0.25

    // The member selected in the roster / organisation chart (empty = none). Read by the Developer Tools page.
    [[nodiscard]] const std::string& SelectedMemberId();

    // Health banner (same as on the organisation and roster pages)
    void RenderHealthBanner();
}
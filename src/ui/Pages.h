#pragma once

namespace SW::UI::Pages
{
    void __stdcall OrgTree();
    void __stdcall Roster();
    void __stdcall Orders();
    void __stdcall Candidates();
    void __stdcall Stations();   // v0.25

    // Health banner (same as on the organisation and roster pages)
    void RenderHealthBanner();
}
# SKSE Menu Framework 3 (SMF) panels

- SMF is a separate in-game panel opened with **F1** ("Mod Control Panel"), not SkyUI MCM. Users often look in MCM - say so in test steps.
- Install the SMF mod (Nexus 120352); copy its single header SKSEMenuFramework.h (from QTR-Modding/SKSE-Menu-Framework-3 or the example repo) into the project include folder and pin it in git.
- The header wraps ImGui in namespace ImGuiMCP; functions are resolved from SKSEMenuFramework.dll at runtime.

## Registration
~~~cpp
if (!SKSEMenuFramework::IsInstalled()) return;          // checks Data/SKSE/Plugins/SKSEMenuFramework.dll
SKSEMenuFramework::SetSection("My Mod");                  // left-column section title
SKSEMenuFramework::AddSectionItem("Overview", RenderOverview);   // void __stdcall RenderOverview()
~~~
Section and item titles are fixed when registered - a language switch updates page content immediately but menu titles only after restart. Register optional pages (developer tools) behind a setting.

## Widgets that worked
SeparatorText, Text/TextWrapped/TextColored/TextDisabled, BulletText, Button, Checkbox, BeginCombo/Selectable/EndCombo, InputText, InputTextWithHint, InputScalar (ImGuiDataType_U32, "%06X", CharsHexadecimal), InputInt, TreeNodeEx/TreePop, IsItemClicked, IsItemHovered + SetTooltip, BeginTable/TableSetupColumn/TableHeadersRow/TableNextRow/TableNextColumn/EndTable, TableGetSortSpecs, Indent/Unindent, Spacing.

## Gotchas
- Flag enums are plain enums: combining with | yields int; declare variables with the typedef (ImGuiMCP::ImGuiTreeNodeFlags flags = A | B;) instead of auto, otherwise |= does not compile (C2678).
- Labels need stable IDs across languages: "<translated text>##<id>".
- Two-column layouts: a 2-column BeginTable with SizingStretchProp works well (tree left, details right).
- Sortable tables: ImGuiTableFlags_Sortable, give each column a user ID (4th TableSetupColumn argument), read specs->Specs[0].ColumnUserID and SortDirection every frame; mark non-sortable columns with ImGuiTableColumnFlags_NoSort.
- Tree leaves: ImGuiTreeNodeFlags_Leaf | NoTreePushOnOpen (no TreePop needed); add Selected for the current item.
- Chinese text needs EnableChinese = true in Data/SKSE/Plugins/SKSEMenuFramework.ini (SMF ships the font). Detect and warn when the UI language is Chinese and the flag is off.
- Header warnings C4099/C5054 come from the SMF header; ignore.
- Render callbacks run every frame: never call game functions there; read snapshots.

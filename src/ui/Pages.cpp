#include "ui/Pages.h"

#include "core/Settings.h"
#include "domain/Names.h"
#include "game/Warband.h"
#include "l10n/Localization.h"

#include "SKSEMenuFramework.h"

namespace SW::UI::Pages
{
    using namespace Domain;
    namespace G = SW::Game;

    namespace
    {
        // Selection shared by both pages (UI thread only).
        std::string selectedMember;
        char        searchBuffer[64] = "";

        const ImGuiMCP::ImVec4 kWarn{ 1.0f, 0.75f, 0.25f, 1.0f };
        const ImGuiMCP::ImVec4 kError{ 1.0f, 0.4f, 0.4f, 1.0f };
        const ImGuiMCP::ImVec4 kMuted{ 0.6f, 0.6f, 0.6f, 1.0f };

        // ------------------------------------------------------------ localized names
        std::string MemberName(const Member& a_member)
        {
            return L10n::Data("member." + a_member.id + ".name", a_member.name);
        }
        std::string MemberTitle(const Member& a_member)
        {
            return L10n::Data("member." + a_member.id + ".title", a_member.title);
        }
        std::string UnitName(const Unit& a_unit) { return L10n::Data("unit." + a_unit.id + ".name", a_unit.name); }
        std::string PostName(const Post& a_post) { return L10n::Data("post." + a_post.id + ".name", a_post.name); }

        template <class E>
        const char* EnumText(std::string_view a_prefix, E a_value)
        {
            return L10n::T(std::string(a_prefix) + "." + std::string(Names::ToName(a_value)));
        }

        std::string RankTitle(const RankDef& a_rank)
        {
            return L10n::T(RankSystem::TitleKey(a_rank.code, Settings::Get().rankScheme));
        }

        // Text badge for a rank: enlisted/NCO chevrons, officer pips, generals and supreme stars.
        std::string Badge(const RankDef& a_rank)
        {
            switch (a_rank.category) {
            case RankCategory::Enlisted:
                return std::string(static_cast<std::size_t>(a_rank.level), '|');
            case RankCategory::Nco:
                return std::string(static_cast<std::size_t>(a_rank.level - 2), '^');
            case RankCategory::CompanyOfficer:
                return std::string(static_cast<std::size_t>(a_rank.level - 5), 'o');
            case RankCategory::FieldOfficer:
                return std::string(static_cast<std::size_t>(a_rank.level - 8), 'O');
            case RankCategory::General:
                return "*";
            case RankCategory::Supreme:
                return "***";
            }
            return {};
        }

        std::string RankText(const G::Model& a_model, const Member& a_member)
        {
            const auto* grant = a_model.ranks.GrantOf(a_member.id);
            const auto* rank = a_model.ranks.RankOf(a_member.id);
            if (!grant || !rank) {
                return L10n::T("rank.none");
            }
            auto text = RankTitle(*rank);
            if (grant->type != RankType::Regular) {
                text += std::string(" (") + EnumText("rankType", grant->type) + ")";
            }
            return text;
        }

        std::string RangeText(const G::Model& a_model, const Post& a_post)
        {
            if (a_post.range.Empty()) {
                return "-";
            }
            const auto* min = a_model.roster.FindRank(a_post.range.minCode);
            const auto* max = a_model.roster.FindRank(a_post.range.maxCode);
            if (!min || !max) {
                return "-";
            }
            return min == max ? RankTitle(*min) : RankTitle(*min) + " - " + RankTitle(*max);
        }

        const char* ModeMark(AssignmentMode a_mode) { return L10n::T(std::string("mark.") + std::string(Names::ToName(a_mode))); }

        // Status shown in the roster: installation and presence override the configured status.
        std::string StatusText(const Member& a_member, const G::RuntimeSnapshot* a_runtime)
        {
            if (a_member.isPlayer) {
                return L10n::T("status.player");
            }
            const G::MemberRuntime* runtime = nullptr;
            if (a_runtime) {
                if (const auto it = a_runtime->members.find(a_member.id); it != a_runtime->members.end()) {
                    runtime = &it->second;
                }
            }
            const bool installed = runtime && runtime->installed;
            if (!installed && (a_member.forms.empty() || a_member.status == MemberStatus::Active || a_member.status == MemberStatus::Recruiting)) {
                if (a_member.nexusId) {
                    return L10n::Format("status.notInstalledNexus", { { "id", std::to_string(*a_member.nexusId) } });
                }
                return L10n::T("status.notInstalled");
            }
            if (a_member.status != MemberStatus::Active) {
                return EnumText("status", a_member.status);
            }
            switch (runtime->presence) {
            case G::Presence::Dead:
                return L10n::T("status.dead");
            case G::Presence::Following:
                return L10n::T("status.following");
            case G::Presence::Nearby:
                return L10n::T("status.nearby");
            default:
                return L10n::T("status.onDuty");
            }
        }

        // ------------------------------------------------------------ health banner
        void RenderHealth(const G::RuntimeSnapshot* a_runtime)
        {
            if (!a_runtime) {
                return;
            }
            std::vector<G::HealthItem> items = a_runtime->health;
            if (L10n::CurrentCode() != "en") {
                // EnableChinese is checked against the active interface language
                std::ifstream file(std::filesystem::path("Data") / "SKSE" / "Plugins" / "SKSEMenuFramework.ini");
                std::string   line;
                bool          enabled = false;
                while (std::getline(file, line)) {
                    if (line.find("EnableChinese") != std::string::npos) {
                        enabled = line.find("true") != std::string::npos;
                    }
                }
                if (!enabled && L10n::CurrentCode() == "zh-CN") {
                    items.push_back({ G::HealthLevel::Warning, "health.smfChinese", {} });
                }
            }
            for (const auto& item : items) {
                const auto text = L10n::Format(item.key, { { "arg", item.arg } });
                if (item.level == G::HealthLevel::Info) {
                    ImGuiMCP::TextColored(kMuted, "%s", text.c_str());
                } else {
                    ImGuiMCP::TextColored(item.level == G::HealthLevel::Error ? kError : kWarn, "%s", text.c_str());
                }
            }
            if (!items.empty()) {
                ImGuiMCP::Separator();
            }
        }

        // ------------------------------------------------------------ profile panel
        void RenderProfile(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime)
        {
            const auto* member = a_model.roster.FindMember(selectedMember);
            if (!member) {
                ImGuiMCP::TextDisabled("%s", L10n::T("profile.selectHint"));
                return;
            }
            const auto title = MemberTitle(*member);
            ImGuiMCP::SeparatorText(title.empty() ? MemberName(*member).c_str() : (MemberName(*member) + "  \"" + title + "\"").c_str());

            // post block
            ImGuiMCP::Text("%s", L10n::T("profile.posts"));
            const auto assignments = a_model.posts.AssignmentsOf(member->id);
            if (assignments.empty()) {
                ImGuiMCP::BulletText("%s", L10n::T("mode.unassigned"));
            }
            for (const auto* assignment : assignments) {
                const auto* post = a_model.roster.FindPost(assignment->post);
                const auto* unit = post ? a_model.roster.FindUnit(post->unit) : nullptr;
                if (!post) {
                    continue;
                }
                auto line = std::format("{} / {}  [{}]  {}", unit ? UnitName(*unit) : "?", PostName(*post), ModeMark(assignment->mode),
                    EnumText("grade", post->grade));
                ImGuiMCP::BulletText("%s", line.c_str());
                ImGuiMCP::Indent();
                const auto fit = a_model.posts.FitOf(*assignment);
                const auto range = L10n::Format("profile.range", { { "range", RangeText(a_model, *post) } });
                if (fit == RankFit::UnderRanked || fit == RankFit::OverRanked) {
                    ImGuiMCP::TextColored(kWarn, "%s  %s", range.c_str(), EnumText("fit", fit));
                } else {
                    ImGuiMCP::TextDisabled("%s", range.c_str());
                }
                ImGuiMCP::Unindent();
            }

            // rank block
            ImGuiMCP::Spacing();
            ImGuiMCP::Text("%s", L10n::T("profile.rank"));
            if (const auto* rank = a_model.ranks.RankOf(member->id)) {
                const auto* grant = a_model.ranks.GrantOf(member->id);
                ImGuiMCP::BulletText("[%s]  %s  (%s, %s)", Badge(*rank).c_str(), RankText(a_model, *member).c_str(), rank->code.c_str(), EnumText("rankCategory", rank->category));
                if (grant && !grant->since.empty()) {
                    ImGuiMCP::BulletText("%s %s", L10n::T("profile.since"), grant->since.c_str());
                }
            } else {
                ImGuiMCP::BulletText("%s", L10n::T("rank.none"));
            }

            // other
            ImGuiMCP::Spacing();
            ImGuiMCP::Text("%s", L10n::T("profile.other"));
            ImGuiMCP::BulletText("%s: %s", L10n::T("profile.status"), StatusText(*member, a_runtime).c_str());
            if (!member->isPlayer) {
                ImGuiMCP::BulletText("%s: %s", L10n::T("profile.track"), EnumText("track", member->track));
            }
            if (a_runtime) {
                if (const auto it = a_runtime->members.find(member->id); it != a_runtime->members.end()) {
                    if (!it->second.location.empty()) {
                        ImGuiMCP::BulletText("%s: %s", L10n::T("profile.location"), it->second.location.c_str());
                    }
                    if (it->second.installed) {
                        ImGuiMCP::BulletText("%s: %s", L10n::T("profile.source"), it->second.formText.c_str());
                    }
                }
            }
            if (member->nexusId) {
                ImGuiMCP::BulletText("%s: %u", L10n::T("profile.nexus"), *member->nexusId);
            }
            const auto bio = L10n::Data("member." + member->id + ".bio", member->bio);
            if (!bio.empty()) {
                ImGuiMCP::Spacing();
                ImGuiMCP::TextWrapped("%s", bio.c_str());
            }
            const auto notes = L10n::Data("member." + member->id + ".notes", member->notes);
            if (!notes.empty()) {
                ImGuiMCP::TextColored(kMuted, "%s: %s", L10n::T("profile.notes"), notes.c_str());
            }
        }

        // ------------------------------------------------------------ org tree
        void RenderHolder(const G::Model& a_model, const Post& a_post, const Assignment* a_holder)
        {
            std::string label;
            if (!a_holder) {
                label = std::format("{}  {}", PostName(a_post), L10n::T("org.vacant"));
                ImGuiMCP::TreeNodeEx((label + "##" + a_post.id).c_str(), ImGuiMCP::ImGuiTreeNodeFlags_Leaf | ImGuiMCP::ImGuiTreeNodeFlags_NoTreePushOnOpen);
                return;
            }
            const auto* member = a_model.roster.FindMember(a_holder->member);
            const auto  fit = a_model.posts.FitOf(*a_holder);
            const bool  warn = fit == RankFit::UnderRanked || fit == RankFit::OverRanked;
            label = std::format("{}  {} [{}]{}", PostName(a_post), member ? MemberName(*member) : a_holder->member, ModeMark(a_holder->mode), warn ? "  (!)" : "");
            ImGuiMCP::ImGuiTreeNodeFlags flags = ImGuiMCP::ImGuiTreeNodeFlags_Leaf | ImGuiMCP::ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiMCP::ImGuiTreeNodeFlags_SpanAvailWidth;
            if (a_holder->member == selectedMember) {
                flags |= ImGuiMCP::ImGuiTreeNodeFlags_Selected;
            }
            ImGuiMCP::TreeNodeEx((label + "##" + a_post.id + "." + a_holder->member).c_str(), flags);
            if (ImGuiMCP::IsItemClicked()) {
                selectedMember = a_holder->member;
            }
            if (warn && ImGuiMCP::IsItemHovered()) {
                ImGuiMCP::SetTooltip("%s", L10n::Format("org.fitTooltip", { { "fit", EnumText("fit", fit) }, { "rank", member ? RankText(a_model, *member) : "" },
                                                                             { "range", RangeText(a_model, a_post) } }).c_str());
            }
        }

        void RenderUnit(const G::Model& a_model, const Unit& a_unit, int a_depth)
        {
            const auto  count = a_model.posts.OwnCountOf(a_unit.id);
            const auto* chief = a_model.posts.ChiefOf(a_unit.id);
            auto        label = UnitName(a_unit);
            if (chief) {
                label += "  -  " + MemberName(*chief);
            }
            if (count.total > 0) {
                label += std::format("  {}/{}", count.filled, count.total);
                if (count.designated > 0) {
                    label += "  " + L10n::Format("org.designatedCount", { { "n", std::to_string(count.designated) } });
                }
                if (count.filled == 0 && a_unit.kind == UnitKind::Department) {
                    label += "  " + L10n::Format("org.absent", { { "n", std::to_string(count.total) } });
                } else if (count.filled == 0 && count.designated == 0) {
                    label += std::string("  ") + L10n::T("org.unstaffed");
                }
            }
            ImGuiMCP::ImGuiTreeNodeFlags flags = ImGuiMCP::ImGuiTreeNodeFlags_SpanAvailWidth;
            if (a_depth < 2) {
                flags |= ImGuiMCP::ImGuiTreeNodeFlags_DefaultOpen;
            }
            if (!ImGuiMCP::TreeNodeEx((label + "##unit." + a_unit.id).c_str(), flags)) {
                return;
            }
            for (const auto* post : a_model.posts.PostsOf(a_unit.id)) {
                const auto holders = a_model.posts.HoldersOf(post->id);
                if (holders.empty()) {
                    RenderHolder(a_model, *post, nullptr);
                }
                for (const auto* holder : holders) {
                    RenderHolder(a_model, *post, holder);
                }
            }
            for (const auto* child : a_model.posts.Children(a_unit.id)) {
                RenderUnit(a_model, *child, a_depth + 1);
            }
            ImGuiMCP::TreePop();
        }

        bool Prepare(std::shared_ptr<const G::Model>& a_model, std::shared_ptr<const G::RuntimeSnapshot>& a_runtime)
        {
            G::Warband::Get().RequestRefresh();
            a_model = G::Warband::Get().GetModel();
            a_runtime = G::Warband::Get().GetRuntime();
            RenderHealth(a_runtime.get());
            if (!a_model) {
                ImGuiMCP::TextColored(kError, "%s", L10n::T("health.noData"));
                return false;
            }
            return true;
        }
    }

    void RenderHealthBanner()
    {
        G::Warband::Get().RequestRefresh();
        const auto runtime = G::Warband::Get().GetRuntime();
        RenderHealth(runtime.get());
    }

    void __stdcall OrgTree()
    {
        std::shared_ptr<const G::Model>           model;
        std::shared_ptr<const G::RuntimeSnapshot> runtime;
        if (!Prepare(model, runtime)) {
            return;
        }
        if (ImGuiMCP::BeginTable("##orgLayout", 2, ImGuiMCP::ImGuiTableFlags_Resizable | ImGuiMCP::ImGuiTableFlags_SizingStretchProp)) {
            ImGuiMCP::TableSetupColumn("tree", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch, 0.55f);
            ImGuiMCP::TableSetupColumn("profile", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch, 0.45f);
            ImGuiMCP::TableNextRow();
            ImGuiMCP::TableNextColumn();
            if (const auto* root = model->posts.Root()) {
                RenderUnit(*model, *root, 0);
            }
            ImGuiMCP::TableNextColumn();
            RenderProfile(*model, runtime.get());
            ImGuiMCP::EndTable();
        }
    }

    void __stdcall Roster()
    {
        std::shared_ptr<const G::Model>           model;
        std::shared_ptr<const G::RuntimeSnapshot> runtime;
        if (!Prepare(model, runtime)) {
            return;
        }
        ImGuiMCP::InputTextWithHint("##search", L10n::T("roster.search"), searchBuffer, sizeof(searchBuffer));
        std::string filter = searchBuffer;
        std::ranges::transform(filter, filter.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        std::vector<const Member*> list;
        for (const auto& member : model->roster.members) {
            auto name = MemberName(member);
            auto lower = name;
            std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (filter.empty() || lower.find(filter) != std::string::npos || member.id.find(filter) != std::string::npos) {
                list.push_back(&member);
            }
        }
        const ImGuiMCP::ImGuiTableFlags flags = ImGuiMCP::ImGuiTableFlags_Borders | ImGuiMCP::ImGuiTableFlags_RowBg | ImGuiMCP::ImGuiTableFlags_Resizable |
                                                ImGuiMCP::ImGuiTableFlags_Sortable;
        if (ImGuiMCP::BeginTable("##roster", 6, flags)) {
            const ImGuiMCP::ImGuiTableColumnFlags noSort = ImGuiMCP::ImGuiTableColumnFlags_NoSort;
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.name"), 0, 0.0f, 0);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.post"), noSort, 0.0f, 1);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.mode"), noSort, 0.0f, 2);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.rank"), ImGuiMCP::ImGuiTableColumnFlags_DefaultSort, 0.0f, 3);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.unit"), 0, 0.0f, 4);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.status"), noSort, 0.0f, 5);
            ImGuiMCP::TableHeadersRow();

            // Sort: rank column = etiquette order, unit column = organisation order, name column = name.
            int  sortColumn = 3;
            bool descending = false;
            if (auto* specs = ImGuiMCP::TableGetSortSpecs(); specs && specs->SpecsCount > 0) {
                sortColumn = static_cast<int>(specs->Specs[0].ColumnUserID);
                descending = specs->Specs[0].SortDirection != ImGuiMCP::ImGuiSortDirection_Ascending;
            }
            std::unordered_map<std::string, int> unitOrder;
            {
                int  next = 0;
                auto visit = [&](auto&& a_self, const std::string& a_unit) -> void {
                    unitOrder[a_unit] = next++;
                    for (const auto* child : model->posts.Children(a_unit)) {
                        a_self(a_self, child->id);
                    }
                };
                if (const auto* root = model->posts.Root()) {
                    visit(visit, root->id);
                }
            }
            const auto unitKey = [&](const Member* a_member) {
                const auto* primary = model->posts.PrimaryOf(a_member->id);
                const auto* post = primary ? model->roster.FindPost(primary->post) : nullptr;
                const auto  it = post ? unitOrder.find(post->unit) : unitOrder.end();
                return it == unitOrder.end() ? 1 << 20 : it->second * 100 + (post->chief ? 0 : 1 + post->order);
            };
            std::ranges::stable_sort(list, [&](const Member* a, const Member* b) {
                bool less = false;
                if (sortColumn == 0) {
                    less = MemberName(*a) < MemberName(*b);
                } else if (sortColumn == 4) {
                    const int ka = unitKey(a), kb = unitKey(b);
                    less = ka != kb ? ka < kb : model->ranks.EtiquetteLess(*a, *b);
                } else {
                    less = model->ranks.EtiquetteLess(*a, *b);
                }
                return less;
            });
            if (descending) {
                std::ranges::reverse(list);
            }
            for (const auto* member : list) {
                ImGuiMCP::TableNextRow();
                ImGuiMCP::TableNextColumn();
                const auto name = MemberName(*member);
                if (ImGuiMCP::Selectable((name + "##row." + member->id).c_str(), member->id == selectedMember)) {
                    selectedMember = member->id;
                }

                const auto* primary = model->posts.PrimaryOf(member->id);
                const auto* post = primary ? model->roster.FindPost(primary->post) : nullptr;
                const auto* unit = post ? model->roster.FindUnit(post->unit) : nullptr;
                const auto  extra = model->posts.AssignmentsOf(member->id).size() - (primary ? 1 : 0);

                ImGuiMCP::TableNextColumn();
                const auto postText = post ? PostName(*post) + (extra > 0 ? std::format(" +{}", extra) : "") : std::string("-");
                ImGuiMCP::Text("%s", postText.c_str());
                ImGuiMCP::TableNextColumn();
                ImGuiMCP::Text("%s", primary ? EnumText("mode", primary->mode) : L10n::T("mode.unassigned"));
                ImGuiMCP::TableNextColumn();
                const auto fit = primary ? model->posts.FitOf(*primary) : RankFit::Fit;
                const auto rankText = RankText(*model, *member);
                if (fit == RankFit::UnderRanked || fit == RankFit::OverRanked) {
                    ImGuiMCP::TextColored(kWarn, "%s (!)", rankText.c_str());
                    if (ImGuiMCP::IsItemHovered()) {
                        ImGuiMCP::SetTooltip("%s", L10n::Format("org.fitTooltip", { { "fit", EnumText("fit", fit) }, { "rank", rankText },
                                                                                   { "range", RangeText(*model, *post) } }).c_str());
                    }
                } else {
                    ImGuiMCP::Text("%s", rankText.c_str());
                }
                ImGuiMCP::TableNextColumn();
                ImGuiMCP::Text("%s", unit ? UnitName(*unit).c_str() : "-");
                ImGuiMCP::TableNextColumn();
                ImGuiMCP::Text("%s", StatusText(*member, runtime.get()).c_str());
            }
            ImGuiMCP::EndTable();
        }
        ImGuiMCP::Spacing();
        RenderProfile(*model, runtime.get());
    }
}
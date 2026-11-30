#include "ui/Pages.h"

#include "core/Settings.h"
#include "domain/Names.h"
#include "domain/Commands.h"
#include "game/Text.h"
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
        const ImGuiMCP::ImVec4 kGood{ 0.55f, 0.85f, 0.55f, 1.0f };

        // Pending order awaiting confirmation (UI thread only).
        std::optional<Command> pending;
        CommandResult          pendingResult;
        int                    appointPost = 0;
        int                    appointMode = 0;
        int                    grantRank = 0;
        int                    grantType = 0;
        bool                   specialApproval = false;
        bool                   promotionOnly = false;
        bool                   openConfirm = false;   // OpenPopup must run outside combo popups
        int                    promoteRank = -1;
        constexpr const char*  kConfirmId = "###swConfirm";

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

        // ------------------------------------------------------------ orders: stage, confirm
        void Stage(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime, Command a_command)
        {
            const GameDate today = a_runtime ? a_runtime->today : GameDate{};
            pendingResult = Domain::Check(a_model.state, a_model.preset, a_model.rules, a_command, today);
            pending = std::move(a_command);
            openConfirm = true;
        }

        void RenderConfirm(const G::Model& a_model)
        {
            const auto title = std::string(L10n::T("confirm.title")) + kConfirmId;
            if (openConfirm) {
                ImGuiMCP::OpenPopup(title.c_str());
                openConfirm = false;
            }
            if (!ImGuiMCP::BeginPopupModal(title.c_str(), nullptr, ImGuiMCP::ImGuiWindowFlags_AlwaysAutoResize)) {
                return;
            }
            const auto order = std::format("{}: {}", G::Text::OrderNumber(pendingResult.orderNumber), G::Text::OrderText(a_model, pendingResult.kind, pendingResult.args));
            ImGuiMCP::Text("%s", order.c_str());
            ImGuiMCP::Separator();
            for (const auto& issue : pendingResult.issues) {
                const auto text = G::Text::IssueText(a_model, issue);
                const auto& color = issue.severity == Severity::Error ? kError : issue.severity == Severity::Warning ? kWarn : kMuted;
                ImGuiMCP::TextColored(color, "%s", text.c_str());
            }
            ImGuiMCP::Spacing();
            const bool ok = pendingResult.Ok() && pending.has_value();
            ImGuiMCP::BeginDisabled(!ok);
            if (ImGuiMCP::Button(L10n::Label("confirm.sign", "sign").c_str())) {
                G::Warband::Get().Submit(*pending);
                pending.reset();
                ImGuiMCP::CloseCurrentPopup();
            }
            ImGuiMCP::EndDisabled();
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button(L10n::Label("confirm.cancel", "cancel").c_str())) {
                pending.reset();
                ImGuiMCP::CloseCurrentPopup();
            }
            ImGuiMCP::EndPopup();
        }

        // Posts in organisation order (for the appoint list).
        std::vector<const Post*> PostsInOrder(const G::Model& a_model)
        {
            std::vector<const Post*> out;
            auto visit = [&](auto&& a_self, const std::string& a_unit) -> void {
                for (const auto* post : a_model.posts.PostsOf(a_unit)) {
                    out.push_back(post);
                }
                for (const auto* child : a_model.posts.Children(a_unit)) {
                    a_self(a_self, child->id);
                }
            };
            if (const auto* root = a_model.posts.Root()) {
                visit(visit, root->id);
            }
            return out;
        }

        void RenderActions(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime, const Member& a_member)
        {
            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(L10n::T("action.title"));
            const GameDate today = a_runtime ? a_runtime->today : GameDate{};

            // --- current posts: dismiss / change mode
            for (const auto* assignment : a_model.posts.AssignmentsOf(a_member.id)) {
                const auto postName = G::Text::PostFullName(a_model, assignment->post);
                ImGuiMCP::Text("%s [%s]", postName.c_str(), ModeMark(assignment->mode));
                ImGuiMCP::SameLine();
                if (ImGuiMCP::SmallButton(L10n::Label("action.dismiss", "dis." + assignment->post).c_str())) {
                    Stage(a_model, a_runtime, DismissCmd{ a_member.id, assignment->post });
                }
                if (assignment->primary) {
                    ImGuiMCP::SameLine();
                    ImGuiMCP::SetNextItemWidth(140.0f);
                    if (ImGuiMCP::BeginCombo(("##mode." + assignment->post).c_str(), EnumText("mode", assignment->mode))) {
                        for (auto mode : { AssignmentMode::Formal, AssignmentMode::Acting, AssignmentMode::Designate }) {
                            if (ImGuiMCP::Selectable(EnumText("mode", mode), mode == assignment->mode) && mode != assignment->mode) {
                                Stage(a_model, a_runtime, SetModeCmd{ a_member.id, assignment->post, mode });
                            }
                        }
                        ImGuiMCP::EndCombo();
                    }
                }
            }

            // --- appoint / transfer
            const auto posts = PostsInOrder(a_model);
            if (!posts.empty()) {
                appointPost = std::clamp(appointPost, 0, static_cast<int>(posts.size()) - 1);
                ImGuiMCP::SetNextItemWidth(260.0f);
                const auto postLabel = [&](const Post& a_post) {
                    const auto* unit = a_model.roster.FindUnit(a_post.unit);
                    return (unit ? UnitName(*unit) + " · " : std::string{}) + PostName(a_post);
                };
                if (ImGuiMCP::BeginCombo("##appointPost", postLabel(*posts[appointPost]).c_str())) {
                    for (int i = 0; i < static_cast<int>(posts.size()); ++i) {
                        std::string inPost, designated;
                        for (const auto* h : a_model.posts.HoldersOf(posts[i]->id)) {
                            auto& list = h->mode == AssignmentMode::Designate ? designated : inPost;
                            list += (list.empty() ? "" : L10n::T("list.separator")) + G::Text::MemberName(a_model, h->member);
                        }
                        std::string label = postLabel(*posts[i]) + "  ";
                        if (!inPost.empty()) {
                            label += L10n::Format("appoint.holder", { { "names", inPost } });
                        } else {
                            label += L10n::T("appoint.vacant");
                        }
                        if (!designated.empty()) {
                            label += " " + L10n::Format("appoint.designate", { { "names", designated } });
                        }
                        if (ImGuiMCP::Selectable((label + "##p" + posts[i]->id).c_str(), i == appointPost)) {
                            appointPost = i;
                        }
                    }
                    ImGuiMCP::EndCombo();
                }
                static const AssignmentMode kModes[] = { AssignmentMode::Formal, AssignmentMode::Acting, AssignmentMode::Concurrent, AssignmentMode::Designate };
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(120.0f);
                if (ImGuiMCP::BeginCombo("##appointMode", EnumText("mode", kModes[appointMode]))) {
                    for (int i = 0; i < 4; ++i) {
                        if (ImGuiMCP::Selectable(EnumText("mode", kModes[i]), i == appointMode)) {
                            appointMode = i;
                        }
                    }
                    ImGuiMCP::EndCombo();
                }
                ImGuiMCP::SameLine();
                if (ImGuiMCP::Button(L10n::Label("action.appoint", "appoint").c_str())) {
                    Stage(a_model, a_runtime, AppointCmd{ a_member.id, posts[appointPost]->id, kModes[appointMode] });
                }
            }

            // --- rank: first grant / honorary, or promotion (any higher rank; skipping or early needs special approval)
            std::vector<const RankDef*> ranks;
            const auto*                 top = a_model.roster.FindRank(a_model.rules.maxByCommand);
            for (const auto& r : a_model.roster.ladder) {
                if (!top || r.level <= top->level) {
                    ranks.push_back(&r);
                }
            }
            const auto* grant = a_model.ranks.GrantOf(a_member.id);
            const auto* current = a_model.ranks.RankOf(a_member.id);
            if (grant && current && grant->type == RankType::Regular) {
                std::vector<const RankDef*> higher;
                for (const auto* r : ranks) {
                    if (r->level > current->level) higher.push_back(r);
                }
                if (higher.empty()) {
                    ImGuiMCP::TextDisabled("%s", L10n::T("action.topRank"));
                } else {
                    if (promoteRank < 0 || promoteRank >= static_cast<int>(higher.size())) {
                        promoteRank = 0;   // next rank by default
                    }
                    ImGuiMCP::SetNextItemWidth(160.0f);
                    if (ImGuiMCP::BeginCombo("##promoteRank", G::Text::RankTitle(*higher[promoteRank]).c_str())) {
                        for (int i = 0; i < static_cast<int>(higher.size()); ++i) {
                            if (ImGuiMCP::Selectable((G::Text::RankTitle(*higher[i]) + "##pr" + higher[i]->code).c_str(), i == promoteRank)) {
                                promoteRank = i;
                            }
                        }
                        ImGuiMCP::EndCombo();
                    }
                    ImGuiMCP::SameLine();
                    if (ImGuiMCP::Button(L10n::Label("action.promoteTo", "promote").c_str())) {
                        Stage(a_model, a_runtime, PromoteCmd{ a_member.id, higher[promoteRank]->code, specialApproval });
                    }
                    ImGuiMCP::SameLine();
                    ImGuiMCP::Checkbox(L10n::Label("action.special", "special").c_str(), &specialApproval);
                    if (const auto promo = Domain::Promotion(a_model.roster, a_model.rules, a_member.id, today)) {
                        ImGuiMCP::SameLine();
                        const auto days = L10n::Format("action.daysInRank", { { "days", std::to_string(std::max(promo->days, 0)) }, { "min", std::to_string(promo->minDays) } });
                        ImGuiMCP::TextColored(promo->eligible ? kGood : kMuted, "%s", days.c_str());
                    }
                }
            } else if (!ranks.empty()) {
                grantRank = std::clamp(grantRank, 0, static_cast<int>(ranks.size()) - 1);
                ImGuiMCP::SetNextItemWidth(160.0f);
                if (ImGuiMCP::BeginCombo("##grantRank", G::Text::RankTitle(*ranks[grantRank]).c_str())) {
                    for (int i = 0; i < static_cast<int>(ranks.size()); ++i) {
                        if (ImGuiMCP::Selectable((G::Text::RankTitle(*ranks[i]) + "##r" + ranks[i]->code).c_str(), i == grantRank)) {
                            grantRank = i;
                        }
                    }
                    ImGuiMCP::EndCombo();
                }
                static const RankType kTypes[] = { RankType::Regular, RankType::Honorary };
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(100.0f);
                if (ImGuiMCP::BeginCombo("##grantType", EnumText("rankType", kTypes[grantType]))) {
                    for (int i = 0; i < 2; ++i) {
                        if (ImGuiMCP::Selectable(EnumText("rankType", kTypes[i]), i == grantType)) {
                            grantType = i;
                        }
                    }
                    ImGuiMCP::EndCombo();
                }
                ImGuiMCP::SameLine();
                if (ImGuiMCP::Button(L10n::Label("action.grant", "grant").c_str())) {
                    Stage(a_model, a_runtime, GrantRankCmd{ a_member.id, ranks[grantRank]->code, kTypes[grantType] });
                }
            }

            // --- membership
            if (a_member.status == MemberStatus::Active) {
                if (!a_member.isPlayer && ImGuiMCP::Button(L10n::Label("action.discharge", "discharge").c_str())) {
                    Stage(a_model, a_runtime, DischargeCmd{ a_member.id });
                }
            } else if (ImGuiMCP::Button(L10n::Label("action.enlist", "enlist").c_str())) {
                Stage(a_model, a_runtime, EnlistCmd{ a_member.id });
            }
        }

        void RenderHistory(const G::Model& a_model, const Member& a_member)
        {
            if (ImGuiMCP::CollapsingHeader(L10n::Label("history.posts", "hp").c_str())) {
                for (auto it = a_model.state.postHistory.rbegin(); it != a_model.state.postHistory.rend(); ++it) {
                    if (it->member != a_member.id) continue;
                    const auto line = std::format("{}  {}  {}: {} [{}]", G::Text::Date(it->date), G::Text::OrderNumber(it->order),
                        EnumText("change", it->change), G::Text::PostFullName(a_model, it->post), ModeMark(it->mode));
                    ImGuiMCP::BulletText("%s", line.c_str());
                }
            }
            if (ImGuiMCP::CollapsingHeader(L10n::Label("history.ranks", "hr").c_str())) {
                for (auto it = a_model.state.rankHistory.rbegin(); it != a_model.state.rankHistory.rend(); ++it) {
                    if (it->member != a_member.id) continue;
                    const auto to = G::Text::RankTitle(a_model, it->to);
                    const auto rank = it->from.empty() ? to : G::Text::RankTitle(a_model, it->from) + " -> " + to;
                    const auto line = std::format("{}  {}  {}: {}{}", G::Text::Date(it->date), G::Text::OrderNumber(it->order), EnumText("change", it->change), rank,
                        it->type == RankType::Regular ? std::string{} : std::string(" (") + EnumText("rankType", it->type) + ")");
                    ImGuiMCP::BulletText("%s", line.c_str());
                }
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

            if (a_model.hasState) {
                RenderActions(a_model, a_runtime, *member);
                RenderHistory(a_model, *member);
            }
            RenderConfirm(a_model);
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
                promoteRank = -1;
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
            const auto gaps = Domain::SquadGaps(a_model.roster, a_unit.id);
            if (!gaps.empty()) {
                label += "  (!)";
            }
            const bool open = ImGuiMCP::TreeNodeEx((label + "##unit." + a_unit.id).c_str(), flags);
            if (!gaps.empty() && ImGuiMCP::IsItemHovered()) {
                std::string tip;
                for (const auto& gap : gaps) {
                    const auto* post = a_model.roster.FindPost(gap.post);
                    tip += (tip.empty() ? "" : "\n") + L10n::Format(gap.designate.empty() ? "org.gap" : "org.gapDesignate",
                        { { "role", EnumText("role", gap.role) }, { "post", post ? PostName(*post) : gap.post }, { "member", G::Text::MemberName(a_model, gap.designate) } });
                }
                ImGuiMCP::SetTooltip("%s", tip.c_str());
            }
            if (!open) {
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
        ImGuiMCP::SameLine();
        ImGuiMCP::Checkbox(L10n::Label("roster.promotionOnly", "promoOnly").c_str(), &promotionOnly);
        const GameDate today = runtime ? runtime->today : GameDate{};
        std::string filter = searchBuffer;
        std::ranges::transform(filter, filter.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        std::vector<const Member*> list;
        for (const auto& member : model->roster.members) {
            auto name = MemberName(member);
            auto lower = name;
            std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (promotionOnly) {
                const auto promo = Domain::Promotion(model->roster, model->rules, member.id, today);
                if (!promo || !promo->eligible) {
                    continue;
                }
            }
            if (filter.empty() || lower.find(filter) != std::string::npos || member.id.find(filter) != std::string::npos) {
                list.push_back(&member);
            }
        }
        const ImGuiMCP::ImGuiTableFlags flags = ImGuiMCP::ImGuiTableFlags_Borders | ImGuiMCP::ImGuiTableFlags_RowBg | ImGuiMCP::ImGuiTableFlags_Resizable |
                                                ImGuiMCP::ImGuiTableFlags_Sortable;
        if (ImGuiMCP::BeginTable("##roster", 7, flags)) {
            const ImGuiMCP::ImGuiTableColumnFlags noSort = ImGuiMCP::ImGuiTableColumnFlags_NoSort;
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.name"), 0, 0.0f, 0);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.post"), noSort, 0.0f, 1);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.mode"), noSort, 0.0f, 2);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.rank"), ImGuiMCP::ImGuiTableColumnFlags_DefaultSort, 0.0f, 3);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.unit"), 0, 0.0f, 4);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.status"), noSort, 0.0f, 5);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.inRank"), noSort, 0.0f, 6);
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
                    promoteRank = -1;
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
                ImGuiMCP::TableNextColumn();
                if (const auto promo = Domain::Promotion(model->roster, model->rules, member->id, today); promo && promo->days >= 0) {
                    if (promo->eligible) {
                        ImGuiMCP::TextColored(kGood, "%s", L10n::Format("roster.eligible", { { "days", std::to_string(promo->days) } }).c_str());
                    } else {
                        ImGuiMCP::Text("%s", L10n::Format("roster.days", { { "days", std::to_string(promo->days) } }).c_str());
                    }
                } else {
                    ImGuiMCP::TextDisabled("-");
                }
            }
            ImGuiMCP::EndTable();
        }
        ImGuiMCP::Spacing();
        RenderProfile(*model, runtime.get());
    }

    void __stdcall Orders()
    {
        std::shared_ptr<const G::Model>           model;
        std::shared_ptr<const G::RuntimeSnapshot> runtime;
        if (!Prepare(model, runtime)) {
            return;
        }
        if (!model->hasState) {
            ImGuiMCP::TextDisabled("%s", L10n::T("orders.noSave"));
            return;
        }
        const ImGuiMCP::ImGuiTableFlags flags = ImGuiMCP::ImGuiTableFlags_Borders | ImGuiMCP::ImGuiTableFlags_RowBg | ImGuiMCP::ImGuiTableFlags_Resizable;
        if (ImGuiMCP::BeginTable("##orders", 3, flags)) {
            ImGuiMCP::TableSetupColumn(L10n::T("orders.col.number"), ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 110.0f);
            ImGuiMCP::TableSetupColumn(L10n::T("orders.col.date"), ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 220.0f);
            ImGuiMCP::TableSetupColumn(L10n::T("orders.col.text"), ImGuiMCP::ImGuiTableColumnFlags_WidthStretch);
            ImGuiMCP::TableHeadersRow();
            for (auto it = model->state.orders.rbegin(); it != model->state.orders.rend(); ++it) {
                ImGuiMCP::TableNextRow();
                ImGuiMCP::TableNextColumn();
                ImGuiMCP::Text("%s", G::Text::OrderNumber(it->number).c_str());
                ImGuiMCP::TableNextColumn();
                ImGuiMCP::Text("%s", G::Text::Date(it->date).c_str());
                ImGuiMCP::TableNextColumn();
                ImGuiMCP::TextWrapped("%s", G::Text::OrderText(*model, *it).c_str());
            }
            ImGuiMCP::EndTable();
        }
    }
}
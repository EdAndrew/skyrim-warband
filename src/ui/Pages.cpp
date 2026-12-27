#include "ui/Pages.h"

#include <array>
#include <unordered_map>
#include <format>

#include "core/Settings.h"
#include "domain/Commands.h"
#include "domain/MemberId.h"
#include "domain/Names.h"
#include "domain/RankSystem.h"
#include "domain/ClassInference.h"
#include "domain/MemberSheet.h"
#include "domain/Stations.h"
#include "game/Candidates.h"
#include "game/ClassRulesStore.h"
#include "game/Items.h"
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
        // UI thread only
        std::string selectedMember;
        char        searchBuffer[64] = "";

        const ImGuiMCP::ImVec4 kWarn{ 1.0f, 0.75f, 0.25f, 1.0f };
        const ImGuiMCP::ImVec4 kError{ 1.0f, 0.4f, 0.4f, 1.0f };
        const ImGuiMCP::ImVec4 kMuted{ 0.6f, 0.6f, 0.6f, 1.0f };

        std::optional<Command> pending;
        CommandResult          pendingResult;
        bool                   openConfirm = false;  // OpenPopup must run outside combo popups
        std::string            assignPost;             // post picked in the cascading menu (empty = her current post)
        std::string            rankCode;               // rank picked in the grouped menu (empty = no rank)
        bool                   rankPicked = false;
        constexpr const char*  kConfirmId = "###swConfirm";

        // v0.25 stations
        std::string selectedUnit;            // organisation tree: a selected unit shows the unit panel instead of the profile
        int         memberStationChoice = -1;
        int         unitStationChoice = -1;

        void Select(const std::string& a_member)
        {
            selectedUnit.clear();
            if (selectedMember != a_member) {
                selectedMember = a_member;
                assignPost.clear();
                rankPicked = false;
                memberStationChoice = -1;
            }
        }

        void SelectUnit(const std::string& a_unit)
        {
            if (selectedUnit != a_unit) {
                selectedUnit = a_unit;
                unitStationChoice = -1;
            }
        }

        // ------------------------------------------------------------ text helpers
        std::string MemberName(const Member& a_member) { return G::Text::MemberName(a_member); }
        std::string MemberTitle(const Member& a_member) { return G::Text::MemberTitle(a_member); }
        std::string UnitName(const Unit& a_unit) { return G::Text::UnitName(a_unit); }
        std::string PostName(const Post& a_post) { return G::Text::PostName(a_post); }

        template <class E>
        const char* EnumText(std::string_view a_prefix, E a_value)
        {
            return L10n::T(std::string(a_prefix) + "." + std::string(Names::ToName(a_value)));
        }

        std::string RankText(const G::Model& a_model, const Member& a_member)
        {
            const auto* rank = a_model.ranks.RankOf(a_member.id);
            return rank ? G::Text::RankTitle(*rank) : std::string(L10n::T("rank.none"));
        }

        // ------------------------------------------------------------ stations and duty status (v0.25)
        const G::MemberRuntime* RuntimeOf(const G::RuntimeSnapshot* a_runtime, const std::string& a_member)
        {
            if (!a_runtime) {
                return nullptr;
            }
            const auto it = a_runtime->members.find(a_member);
            return it == a_runtime->members.end() ? nullptr : &it->second;
        }

        std::string StationName(const G::Model& a_model, std::string_view a_station)
        {
            const auto* station = FindStation(a_model.state, a_station);
            return station ? station->name : std::string(a_station);
        }

        std::string StationSourceText(const G::Model& a_model, const StationCandidate& a_candidate)
        {
            if (a_candidate.source == StationSource::Personal) {
                return L10n::T("duty.source.personal");
            }
            const auto* unit = a_model.roster.FindUnit(a_candidate.unit);
            return L10n::Format("duty.source.unit", { { "unit", unit ? UnitName(*unit) : a_candidate.unit } });
        }

        // "Posted · Breezehome", "On duty with the Commander", "Not posted" (+ source, + nearby)
        std::string DutyText(const G::Model& a_model, const Member& a_member, const G::MemberRuntime* a_runtime, bool a_withSource)
        {
            if (a_runtime && a_runtime->exempt) {
                return L10n::T("duty.exempt");
            }
            const bool  teammate = a_runtime && a_runtime->teammate;
            const auto  resolved = ResolveStation(a_model.roster, a_model.state, a_member.id);
            const auto  duty = DutyOf(resolved.has_value(), teammate);
            std::string text;
            switch (duty) {
            case DutyStatus::OnDuty:
                text = L10n::T("duty.onDuty");
                break;
            case DutyStatus::Posted:
                text = L10n::Format("duty.posted", { { "station", StationName(a_model, resolved->station) } });
                if (a_withSource) {
                    text += "  (" + StationSourceText(a_model, *resolved) + ")";
                }
                break;
            default:
                text = L10n::T("duty.notPosted");
                break;
            }
            if (duty != DutyStatus::OnDuty && a_runtime && a_runtime->presence == G::Presence::Nearby) {
                text += std::string("  ·  ") + L10n::T("status.nearby");
            }
            return text;
        }

        // Tooltip for the last item: the whole candidate list, the first valid entry marked.
        void CandidateTooltip(const G::Model& a_model, const Member& a_member)
        {
            if (!ImGuiMCP::IsItemHovered() || !ImGuiMCP::BeginTooltip()) {
                return;
            }
            ImGuiMCP::Text("%s", L10n::T("duty.candidates"));
            bool found = false;
            for (const auto& c : CandidateList(a_model.roster, a_model.state, a_member.id)) {
                std::string level;
                if (c.source == StationSource::Personal) {
                    level = L10n::T("duty.cand.personal");
                } else {
                    const auto* unit = a_model.roster.FindUnit(c.unit);
                    level = unit ? UnitName(*unit) : c.unit;
                }
                const auto value = c.station.empty() ? std::string(L10n::T("duty.cand.none")) : StationName(a_model, c.station);
                const bool winner = !found && !c.station.empty();
                found = found || winner;
                const auto line = std::format("{} {}: {}", winner ? ">" : " ", level, value);
                if (winner) {
                    ImGuiMCP::Text("%s", line.c_str());
                } else {
                    ImGuiMCP::TextDisabled("%s", line.c_str());
                }
            }
            ImGuiMCP::TextDisabled("%s", L10n::T("duty.cand.followHint"));
            ImGuiMCP::EndTooltip();
        }

        // Status of a member: text, colour and a small icon drawn with the draw list (independent of the font).
        //   not joined / left = light grey, not posted = dark grey, posted = normal text colour,
        //   out with the Commander = blue, exempt from stations = sand, fallen = red.
        enum class StatusIcon { Dot, Circle, Square, Arrow, Diamond, Cross, Dash };

        struct StatusLook
        {
            std::string       text;
            ImGuiMCP::ImVec4  color{ 1.0f, 1.0f, 1.0f, 1.0f };
            bool              plain{ false };   // use the normal text colour
            StatusIcon        icon{ StatusIcon::Dot };
        };

        const ImGuiMCP::ImVec4 kGreyLight{ 0.62f, 0.62f, 0.62f, 1.0f };
        const ImGuiMCP::ImVec4 kGreyDark{ 0.42f, 0.42f, 0.42f, 1.0f };
        const ImGuiMCP::ImVec4 kBlue{ 0.45f, 0.72f, 1.0f, 1.0f };
        const ImGuiMCP::ImVec4 kSand{ 0.82f, 0.74f, 0.55f, 1.0f };
        const ImGuiMCP::ImVec4 kGold{ 0.95f, 0.80f, 0.40f, 1.0f };

        StatusLook StatusOf(const Member& a_member, const G::RuntimeSnapshot* a_runtime, const G::Model* a_model = nullptr, bool a_withSource = false)
        {
            StatusLook look;
            if (a_member.isPlayer) {
                look.text = L10n::T("status.player");
                look.color = kGold;
                return look;
            }
            const G::MemberRuntime* runtime = nullptr;
            if (a_runtime) {
                if (const auto it = a_runtime->members.find(a_member.id); it != a_runtime->members.end()) {
                    runtime = &it->second;
                }
            }
            const bool installed = runtime && runtime->installed;
            if (!installed && (a_member.forms.empty() || a_member.status == MemberStatus::Active)) {
                look.text = a_member.nexusId ? L10n::Format("status.notInstalledNexus", { { "id", std::to_string(*a_member.nexusId) } }) : std::string(L10n::T("status.notInstalled"));
                look.color = kGreyLight;
                look.icon = StatusIcon::Dash;
                return look;
            }
            if (a_member.status != MemberStatus::Active) {
                look.text = EnumText("status", a_member.status);
                look.color = kGreyLight;
                look.icon = a_member.status == MemberStatus::Left ? StatusIcon::Cross : StatusIcon::Circle;
                return look;
            }
            if (runtime->presence == G::Presence::Dead) {
                look.text = L10n::T("status.dead");
                look.color = kError;
                look.icon = StatusIcon::Cross;
                return look;
            }
            if (a_model && a_model->hasState) {
                look.text = DutyText(*a_model, a_member, runtime, a_withSource);   // v0.25 duty status
                if (runtime->exempt) {
                    look.color = kSand;
                    look.icon = StatusIcon::Diamond;
                } else {
                    const auto duty = DutyOf(ResolveStation(a_model->roster, a_model->state, a_member.id).has_value(), runtime->teammate);
                    if (duty == DutyStatus::OnDuty) {
                        look.color = kBlue;
                        look.icon = StatusIcon::Arrow;
                    } else if (duty == DutyStatus::NotPosted) {
                        look.color = kGreyDark;
                        look.icon = StatusIcon::Square;
                    } else {
                        look.plain = true;
                    }
                }
                return look;
            }
            switch (runtime->presence) {
            case G::Presence::Following:
                look.text = L10n::T("status.following");
                look.color = kBlue;
                look.icon = StatusIcon::Arrow;
                break;
            case G::Presence::Nearby:
                look.text = L10n::T("status.nearby");
                look.plain = true;
                break;
            default:
                look.text = L10n::T("status.onDuty");
                look.plain = true;
                break;
            }
            return look;
        }

        std::string StatusText(const Member& a_member, const G::RuntimeSnapshot* a_runtime, const G::Model* a_model = nullptr, bool a_withSource = false)
        {
            return StatusOf(a_member, a_runtime, a_model, a_withSource).text;
        }

        void DrawStatusIcon(StatusIcon a_icon, ImGuiMCP::ImU32 a_color)
        {
            auto*       draw = ImGuiMCP::GetWindowDrawList();
            const auto  p = ImGuiMCP::GetCursorScreenPos();
            const float h = ImGuiMCP::GetTextLineHeight();
            const float cx = p.x + h * 0.5f, cy = p.y + h * 0.5f, r = h * 0.28f;
            namespace D = ImGuiMCP::ImDrawListManager;
            switch (a_icon) {
            case StatusIcon::Dot:
                D::AddCircleFilled(draw, { cx, cy }, r, a_color, 14);
                break;
            case StatusIcon::Circle:
                D::AddCircle(draw, { cx, cy }, r, a_color, 14, 1.5f);
                break;
            case StatusIcon::Square:
                D::AddRect(draw, { cx - r, cy - r }, { cx + r, cy + r }, a_color, 0.0f, 0, 1.5f);
                break;
            case StatusIcon::Arrow:
                D::AddTriangleFilled(draw, { cx - r * 0.8f, cy - r }, { cx - r * 0.8f, cy + r }, { cx + r, cy }, a_color);
                break;
            case StatusIcon::Diamond:
                D::AddTriangleFilled(draw, { cx, cy - r * 1.2f }, { cx - r, cy }, { cx + r, cy }, a_color);
                D::AddTriangleFilled(draw, { cx, cy + r * 1.2f }, { cx - r, cy }, { cx + r, cy }, a_color);
                break;
            case StatusIcon::Cross:
                D::AddLine(draw, { cx - r, cy - r }, { cx + r, cy + r }, a_color, 1.5f);
                D::AddLine(draw, { cx - r, cy + r }, { cx + r, cy - r }, a_color, 1.5f);
                break;
            case StatusIcon::Dash:
                D::AddLine(draw, { cx - r, cy }, { cx + r, cy }, a_color, 1.5f);
                break;
            }
            ImGuiMCP::Dummy({ h, h });   // reserve the icon's room
        }

        // icon + coloured text on one line
        void RenderStatus(const StatusLook& a_look)
        {
            DrawStatusIcon(a_look.icon, a_look.plain ? ImGuiMCP::GetColorU32(ImGuiMCP::ImGuiCol_Text) : ImGuiMCP::GetColorU32(a_look.color));
            ImGuiMCP::SameLine(0.0f, 4.0f);
            if (a_look.plain) {
                ImGuiMCP::Text("%s", a_look.text.c_str());
            } else {
                ImGuiMCP::TextColored(a_look.color, "%s", a_look.text.c_str());
            }
        }

        // ------------------------------------------------------------ health banner
        void RenderHealth(const G::RuntimeSnapshot* a_runtime)
        {
            if (!a_runtime) {
                return;
            }
            std::vector<G::HealthItem> items = a_runtime->health;
            if (L10n::CurrentCode() == "zh-CN") {
                std::ifstream file(std::filesystem::path("Data") / "SKSE" / "Plugins" / "SKSEMenuFramework.ini");
                std::string   line;
                bool          enabled = false;
                while (std::getline(file, line)) {
                    if (line.find("EnableChinese") != std::string::npos) {
                        enabled = line.find("true") != std::string::npos;
                    }
                }
                if (!enabled) {
                    items.push_back({ G::HealthLevel::Warning, "health.smfChinese", {} });
                }
            }
            for (const auto& item : items) {
                const auto text = L10n::Format(item.key, { { "arg", item.arg } });
                const auto& color = item.level == G::HealthLevel::Info ? kMuted : item.level == G::HealthLevel::Error ? kError : kWarn;
                ImGuiMCP::TextColored(color, "%s", text.c_str());
            }
            if (!items.empty()) {
                ImGuiMCP::Separator();
            }
        }

        // ------------------------------------------------------------ orders: stage and confirm
        void Stage(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime, Command a_command)
        {
            const GameDate today = a_runtime ? a_runtime->today : GameDate{};
            pendingResult = Domain::Check(a_model.state, a_model.preset, a_command, today);
            pending = std::move(a_command);
            openConfirm = true;
        }

        // Station orders that need a marker placed or moved first go through Warband (main thread).
        void SubmitPending(const Command& a_command)
        {
            if (const auto* create = std::get_if<CreateStationCmd>(&a_command)) {
                G::Warband::Get().CreateStationHere(create->name);
            } else if (const auto* move = std::get_if<MoveStationCmd>(&a_command)) {
                G::Warband::Get().MoveStationHere(move->station);
            } else {
                G::Warband::Get().Submit(a_command);
            }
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
            if (pendingResult.Ok()) {
                const auto order = std::format("{}: {}", G::Text::OrderNumber(pendingResult.orderNumber), G::Text::OrderText(a_model, pendingResult.kind, pendingResult.args));
                ImGuiMCP::Text("%s", order.c_str());
            }
            for (const auto& issue : pendingResult.issues) {
                ImGuiMCP::TextColored(issue.severity == Severity::Error ? kError : kMuted, "%s", G::Text::IssueText(a_model, issue).c_str());
            }
            ImGuiMCP::Spacing();
            const bool ok = pendingResult.Ok() && pending.has_value();
            ImGuiMCP::BeginDisabled(!ok);
            if (ImGuiMCP::Button(L10n::Label("confirm.sign", "sign").c_str())) {
                SubmitPending(*pending);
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

        std::string PostLabel(const G::Model& a_model, const Post& a_post, bool a_withHolder)
        {
            const auto* unit = a_model.roster.FindUnit(a_post.unit);
            std::string label = (unit ? UnitName(*unit) + " · " : std::string{}) + PostName(a_post);
            if (a_withHolder) {
                std::string names;
                for (const auto* h : a_model.posts.HoldersOf(a_post.id)) {
                    names += (names.empty() ? "" : L10n::T("list.separator")) + G::Text::MemberName(a_model, h->member);
                }
                label += "  " + (names.empty() ? std::string(L10n::T("org.vacant")) : "(" + names + ")");
            }
            return label;
        }

        // ------------------------------------------------------------ cascading pickers
        // Post list entry: "[unit · ]post  (holders | vacant)"
        std::string PostItemLabel(const G::Model& a_model, const Post& a_post, bool a_withUnit)
        {
            std::string names;
            for (const auto* h : a_model.posts.HoldersOf(a_post.id)) {
                names += (names.empty() ? "" : L10n::T("list.separator")) + G::Text::MemberName(a_model, h->member);
            }
            std::string label;
            if (a_withUnit) {
                if (const auto* unit = a_model.roster.FindUnit(a_post.unit)) {
                    label = UnitName(*unit) + " · ";
                }
            }
            return label + PostName(a_post) + "  " + (names.empty() ? std::string(L10n::T("org.vacant")) : "(" + names + ")");
        }

        // Organisation as nested menus: unit > sub-unit > post. A unit with a single post and no sub-units is one item.
        // Returns true when a post was picked (its id in a_pick).
        bool PostMenu(const G::Model& a_model, const Unit& a_unit, bool a_root, const std::string& a_selected, std::string& a_pick)
        {
            bool       picked = false;
            const auto posts = a_model.posts.PostsOf(a_unit.id);
            const auto children = a_model.posts.Children(a_unit.id);
            const auto item = [&](const Post& a_post, bool a_withUnit) {
                if (ImGuiMCP::MenuItem((PostItemLabel(a_model, a_post, a_withUnit) + "##m." + a_post.id).c_str(), nullptr, a_post.id == a_selected)) {
                    a_pick = a_post.id;
                    picked = true;
                }
            };
            if (!a_root && children.empty()) {
                if (posts.empty()) {
                    return false;
                }
                if (posts.size() == 1) {
                    item(*posts.front(), true);
                    return picked;
                }
            }
            const auto body = [&]() {
                for (const auto* post : posts) {
                    item(*post, false);
                }
                if (!posts.empty() && !children.empty()) {
                    ImGuiMCP::Separator();
                }
                for (const auto* child : children) {
                    picked = PostMenu(a_model, *child, false, a_selected, a_pick) || picked;
                }
            };
            if (a_root) {
                body();
            } else if (ImGuiMCP::BeginMenu((UnitName(a_unit) + "##u." + a_unit.id).c_str())) {
                body();
                ImGuiMCP::EndMenu();
            }
            return picked;
        }

        // Ranks grouped by category, highest first; "no rank" on top. Returns true when something was picked.
        bool RankMenu(const G::Model& a_model, bool a_commander, const std::string& a_selected, std::string& a_pick)
        {
            bool picked = false;
            if (ImGuiMCP::MenuItem((std::string(L10n::T("rank.none")) + "##rk.none").c_str(), nullptr, a_selected.empty())) {
                a_pick.clear();
                picked = true;
            }
            // v0.31: five Lore categories, highest first.
            static constexpr RankCategory kOrder[] = { RankCategory::Supreme, RankCategory::SeniorOfficer,
                RankCategory::Officer, RankCategory::Nco, RankCategory::Enlisted };
            for (const auto category : kOrder) {
                if (category == RankCategory::Supreme && !a_commander) {
                    continue;
                }
                std::vector<const RankDef*> inCategory;
                for (const auto& r : a_model.roster.ladder) {
                    if (r.category == category) inCategory.push_back(&r);
                }
                if (inCategory.empty()) {
                    continue;
                }
                std::ranges::sort(inCategory, [](const RankDef* l, const RankDef* r) { return l->level > r->level; });
                if (ImGuiMCP::BeginMenu((std::string(EnumText("rankCategory", category)) + "##rc." + std::string(Names::ToName(category))).c_str())) {
                    for (const auto* r : inCategory) {
                        if (ImGuiMCP::MenuItem((G::Text::RankTitle(*r) + "##rk." + r->code).c_str(), nullptr, r->code == a_selected)) {
                            a_pick = r->code;
                            picked = true;
                        }
                    }
                    ImGuiMCP::EndMenu();
                }
            }
            return picked;
        }

        // ------------------------------------------------------------ profile actions: post, rank, membership
        void RenderActions(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime, const Member& a_member)
        {
            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(L10n::T("action.title"));

            // post (only members in the warband hold posts): cascading unit > sub-unit > post
            const auto* current = a_model.posts.PostOf(a_member.id);
            const auto* root = a_model.posts.Root();
            if (root && a_member.status == MemberStatus::Active) {
                if (assignPost.empty() || !a_model.roster.FindPost(assignPost)) {
                    assignPost = current ? current->post : std::string{};
                }
                const auto* chosen = assignPost.empty() ? nullptr : a_model.roster.FindPost(assignPost);
                const auto  preview = chosen ? PostItemLabel(a_model, *chosen, true) : std::string(L10n::T("action.choosePost"));
                ImGuiMCP::SetNextItemWidth(360.0f);
                if (ImGuiMCP::BeginCombo("##assignPost", preview.c_str())) {
                    std::string pick;
                    if (PostMenu(a_model, *root, true, assignPost, pick)) {
                        assignPost = pick;
                        ImGuiMCP::CloseCurrentPopup();
                    }
                    ImGuiMCP::EndCombo();
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::BeginDisabled(assignPost.empty());
                if (ImGuiMCP::Button(L10n::Label("action.assign", "assign").c_str())) {
                    Stage(a_model, a_runtime, AssignCmd{ a_member.id, assignPost });
                }
                ImGuiMCP::EndDisabled();
                if (current && !a_member.isPlayer) {
                    ImGuiMCP::SameLine();
                    if (ImGuiMCP::Button(L10n::Label("action.unassign", "unassign").c_str())) {
                        Stage(a_model, a_runtime, UnassignCmd{ a_member.id });
                    }
                }
            }

            // rank, grouped by category
            if (!rankPicked) {
                const auto* own = a_model.ranks.RankOf(a_member.id);
                rankCode = own ? own->code : std::string{};
                rankPicked = true;
            }
            {
                const auto* chosen = rankCode.empty() ? nullptr : a_model.roster.FindRank(rankCode);
                const auto  preview = chosen ? G::Text::RankTitle(*chosen) : std::string(L10n::T("rank.none"));
                ImGuiMCP::SetNextItemWidth(240.0f);
                if (ImGuiMCP::BeginCombo("##setRank", preview.c_str())) {
                    std::string pick;
                    if (RankMenu(a_model, a_member.isPlayer, rankCode, pick)) {
                        rankCode = pick;
                        ImGuiMCP::CloseCurrentPopup();
                    }
                    ImGuiMCP::EndCombo();
                }
                ImGuiMCP::SameLine();
                if (ImGuiMCP::Button(L10n::Label("action.setRank", "setRank").c_str())) {
                    Stage(a_model, a_runtime, SetRankCmd{ a_member.id, rankCode });
                }
            }

            // membership
            if (!a_member.isPlayer) {
                if (a_member.status == MemberStatus::Active) {
                    if (ImGuiMCP::Button(L10n::Label("action.discharge", "discharge").c_str())) {
                        Stage(a_model, a_runtime, DischargeCmd{ a_member.id });
                    }
                } else {
                    ImGuiMCP::TextDisabled("%s", L10n::T("cand.joinHint"));
                }
            }
        }

        void RenderHistory(const G::Model& a_model, const Member& a_member)
        {
            if (ImGuiMCP::CollapsingHeader(L10n::Label("history.posts", "hp").c_str())) {
                for (auto it = a_model.state.postHistory.rbegin(); it != a_model.state.postHistory.rend(); ++it) {
                    if (it->member != a_member.id) continue;
                    const auto line = std::format("{}  {}  {}: {}", G::Text::Date(it->date), G::Text::OrderNumber(it->order), EnumText("change", it->change),
                        G::Text::PostFullName(a_model, it->post));
                    ImGuiMCP::BulletText("%s", line.c_str());
                }
            }
            if (ImGuiMCP::CollapsingHeader(L10n::Label("history.ranks", "hr").c_str())) {
                for (auto it = a_model.state.rankHistory.rbegin(); it != a_model.state.rankHistory.rend(); ++it) {
                    if (it->member != a_member.id) continue;
                    const auto to = it->to.empty() ? std::string(L10n::T("rank.none")) : G::Text::RankTitle(a_model, it->to);
                    const auto rank = it->from.empty() ? to : G::Text::RankTitle(a_model, it->from) + " -> " + to;
                    const auto line = std::format("{}  {}  {}: {}", G::Text::Date(it->date), G::Text::OrderNumber(it->order), EnumText("change", it->change), rank);
                    ImGuiMCP::BulletText("%s", line.c_str());
                }
            }
        }

        // ------------------------------------------------------------ portrait (ORG-06)
        constexpr float kPortraitSize = 96.0f;

        struct PortraitEntry
        {
            std::string path;          // SMF texture path, empty = no file
            bool        failed{ false };   // file exists but LoadTexture returned nothing
        };
        std::unordered_map<std::string, PortraitEntry> portraits;   // member id -> checked once

        PortraitEntry& PortraitOf(const std::string& a_member)
        {
            if (const auto it = portraits.find(a_member); it != portraits.end()) {
                return it->second;
            }
            PortraitEntry entry;
            const auto    dir = std::filesystem::path("Data") / "Interface" / "SkyrimWarband" / "portraits";
            for (const auto* ext : { ".png", ".svg" }) {
                std::error_code ec;
                if (std::filesystem::exists(dir / (a_member + ext), ec)) {
                    entry.path = "Data\\Interface\\SkyrimWarband\\portraits\\" + a_member + ext;
                    break;
                }
            }
            logger::debug("Portrait {}: {}", a_member, entry.path.empty() ? "placeholder"s : entry.path);
            return portraits.emplace(a_member, std::move(entry)).first->second;
        }

        std::string FirstGlyph(const std::string& a_text)
        {
            if (a_text.empty()) {
                return "?";
            }
            const auto  c = static_cast<unsigned char>(a_text[0]);
            std::size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
            auto        glyph = a_text.substr(0, std::min(n, a_text.size()));
            if (n == 1) {
                glyph[0] = static_cast<char>(std::toupper(c));
            }
            return glyph;
        }

        void RenderPortrait(const G::Model& a_model, const Member& a_member)
        {
            auto& entry = PortraitOf(a_member.id);
            if (!entry.path.empty() && !entry.failed) {
                if (auto texture = SKSEMenuFramework::LoadTexture(entry.path, { kPortraitSize, kPortraitSize })) {
                    ImGuiMCP::Image(texture, { kPortraitSize, kPortraitSize });
                    return;
                }
                entry.failed = true;
                logger::warn("Portrait {}: {} could not be loaded", a_member.id, entry.path);
            }
            // placeholder: framed box with the initial and the rank badge
            auto*      draw = ImGuiMCP::GetWindowDrawList();
            const auto p = ImGuiMCP::GetCursorScreenPos();
            const ImGuiMCP::ImVec2 q{ p.x + kPortraitSize, p.y + kPortraitSize };
            ImGuiMCP::ImDrawListManager::AddRectFilled(draw, p, q, ImGuiMCP::GetColorU32(ImGuiMCP::ImGuiCol_FrameBg), 4.0f, 0);
            ImGuiMCP::ImDrawListManager::AddRect(draw, p, q, ImGuiMCP::GetColorU32(ImGuiMCP::ImGuiCol_Border), 4.0f, 0, 2.0f);

            const auto  initial = FirstGlyph(MemberName(a_member));
            const float baseSize = ImGuiMCP::GetFontSize();
            const float bigSize = baseSize * 2.5f;
            const auto  measured = ImGuiMCP::CalcTextSize(initial.c_str());
            const float scale = baseSize > 0.0f ? bigSize / baseSize : 1.0f;
            const ImGuiMCP::ImVec2 at{ p.x + (kPortraitSize - measured.x * scale) * 0.5f, p.y + (kPortraitSize - measured.y * scale) * 0.5f - 8.0f };
            ImGuiMCP::ImDrawListManager::AddText(draw, ImGuiMCP::GetFont(), bigSize, at, ImGuiMCP::GetColorU32(ImGuiMCP::ImGuiCol_Text), initial.c_str());

            if (const auto* rank = a_model.ranks.RankOf(a_member.id)) {
                const auto badge = RankSystem::Badge(*rank);
                const auto size = ImGuiMCP::CalcTextSize(badge.c_str());
                const ImGuiMCP::ImVec2 bp{ p.x + (kPortraitSize - size.x) * 0.5f, q.y - size.y - 6.0f };
                ImGuiMCP::ImDrawListManager::AddText(draw, bp, ImGuiMCP::GetColorU32(kMuted), badge.c_str());
            }
            ImGuiMCP::Dummy({ kPortraitSize, kPortraitSize });
        }

        // ------------------------------------------------------------ personal station (v0.25)
        void RenderMemberStation(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime, const Member& a_member)
        {
            ImGuiMCP::Bullet();
            ImGuiMCP::Text("%s:", L10n::T("profile.station"));
            ImGuiMCP::SameLine();
            const auto& stations = a_model.state.stations;
            if (stations.empty()) {
                ImGuiMCP::TextDisabled("%s", L10n::T("station.noneYet"));
                return;
            }
            const auto personal = MemberStationOf(a_model.state, a_member.id);
            const int  count = static_cast<int>(stations.size()) + 1;   // 0 = follow the unit
            if (memberStationChoice < 0 || memberStationChoice >= count) {
                memberStationChoice = 0;
                for (int i = 1; i < count; ++i) {
                    if (stations[i - 1].id == personal) memberStationChoice = i;
                }
            }
            const auto label = [&](int i) { return i == 0 ? std::string(L10n::T("station.followUnit")) : stations[i - 1].name; };
            ImGuiMCP::SetNextItemWidth(200.0f);
            if (ImGuiMCP::BeginCombo("##memberStation", label(memberStationChoice).c_str())) {
                for (int i = 0; i < count; ++i) {
                    if (ImGuiMCP::Selectable((label(i) + "##ms" + std::to_string(i)).c_str(), i == memberStationChoice)) {
                        memberStationChoice = i;
                    }
                }
                ImGuiMCP::EndCombo();
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::BeginDisabled(memberStationChoice == 0);
            if (ImGuiMCP::Button(L10n::Label("action.assignStation", "assignStation").c_str()) && memberStationChoice > 0) {
                Stage(a_model, a_runtime, SetMemberStationCmd{ a_member.id, stations[memberStationChoice - 1].id });
            }
            ImGuiMCP::EndDisabled();
            if (!personal.empty()) {
                ImGuiMCP::SameLine();
                if (ImGuiMCP::Button(L10n::Label("action.clearStation", "clearStation").c_str())) {
                    Stage(a_model, a_runtime, SetMemberStationCmd{ a_member.id, std::string{} });
                }
            }
            // Followers with their own AI system (not a station, not a rule): the warband leaves her AI alone.
            auto& settings = Settings::Get();
            const auto it = std::ranges::find(settings.stationExempt, a_member.id);
            bool exempt = it != settings.stationExempt.end();
            if (ImGuiMCP::Checkbox(L10n::Label("action.stationExempt", "stationExempt").c_str(), &exempt)) {
                if (exempt) {
                    settings.stationExempt.push_back(a_member.id);
                } else {
                    std::erase(settings.stationExempt, a_member.id);
                }
                (void)settings.Save();
                SKSE::GetTaskInterface()->AddTask([]() { G::Warband::Get().OnStationExemptChanged(); });
            }
            ImGuiMCP::TextDisabled("%s", L10n::T("action.stationExempt.help"));
        }

        // ------------------------------------------------------------ profile panel
        void RenderSheet(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime, const Member& a_member);   // 0.3.3, below

        // a_withSheet: the roster page adds the collapsed "Attributes and abilities" section under the histories.
        void RenderProfile(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime, bool a_withSheet = false)
        {
            const auto* member = a_model.roster.FindMember(selectedMember);
            if (!member) {
                ImGuiMCP::TextDisabled("%s", L10n::T("profile.selectHint"));
                RenderConfirm(a_model);
                return;
            }
            const auto title = MemberTitle(*member);
            ImGuiMCP::SeparatorText(title.empty() ? MemberName(*member).c_str() : (MemberName(*member) + "  \"" + title + "\"").c_str());

            RenderPortrait(a_model, *member);
            ImGuiMCP::SameLine();
            ImGuiMCP::BeginGroup();
            ImGuiMCP::Text("%s", L10n::T("profile.post"));
            if (const auto* a = a_model.posts.PostOf(member->id); a && a_model.roster.FindPost(a->post)) {
                const auto* post = a_model.roster.FindPost(a->post);
                const auto  line = PostLabel(a_model, *post, false) + "  ·  " + EnumText("grade", post->grade);
                ImGuiMCP::BulletText("%s", line.c_str());
            } else if (member->status == MemberStatus::NotJoined) {
                const auto* planned = member->plannedPost.empty() ? nullptr : a_model.roster.FindPost(member->plannedPost);
                const auto  text = planned ? L10n::Format("profile.plannedPost", { { "post", PostLabel(a_model, *planned, false) } }) : std::string(L10n::T("status.notJoined"));
                ImGuiMCP::BulletText("%s", text.c_str());
            } else {
                ImGuiMCP::BulletText("%s", L10n::T("post.unassigned"));
            }

            ImGuiMCP::Spacing();
            ImGuiMCP::Text("%s", L10n::T("profile.rank"));
            if (const auto* rank = a_model.ranks.RankOf(member->id)) {
                ImGuiMCP::BulletText("[%s]  %s  (%s)", RankSystem::Badge(*rank).c_str(), G::Text::RankTitle(*rank).c_str(), EnumText("rankCategory", rank->category));
            } else {
                ImGuiMCP::BulletText("%s", L10n::T("rank.none"));
            }
            ImGuiMCP::EndGroup();

            ImGuiMCP::Spacing();
            ImGuiMCP::Text("%s", L10n::T("profile.other"));
            ImGuiMCP::Bullet();
            ImGuiMCP::Text("%s:", L10n::T("profile.status"));
            ImGuiMCP::SameLine();
            RenderStatus(StatusOf(*member, a_runtime, &a_model, true));
            if (a_model.hasState && !member->isPlayer) {
                if (member->status == MemberStatus::Active) {
                    CandidateTooltip(a_model, *member);
                }
                RenderMemberStation(a_model, a_runtime, *member);
            }
            if (!member->isPlayer) {
                ImGuiMCP::BulletText("%s: %s", L10n::T("profile.track"), EnumText("track", member->track));
            }
            if (a_runtime) {
                if (const auto it = a_runtime->members.find(member->id); it != a_runtime->members.end()) {
                    const auto& live = it->second;
                    if (live.loaded && live.presence != G::Presence::Dead) {   // ORG-07 live status
                        if (live.inCombat) {
                            ImGuiMCP::Bullet();
                            ImGuiMCP::TextColored(kWarn, "%s", L10n::T("profile.inCombat"));
                        }
                        ImGuiMCP::Bullet();
                        ImGuiMCP::Text("%s:", L10n::T("profile.health"));
                        ImGuiMCP::SameLine();
                        const auto overlay = std::format("{:.0f} %", live.health * 100.0f);
                        ImGuiMCP::ProgressBar(live.health, { 160.0f, 0.0f }, overlay.c_str());
                    } else if (live.installed && live.presence != G::Presence::Dead && member->status == MemberStatus::Active) {
                        ImGuiMCP::Bullet();
                        ImGuiMCP::TextDisabled("%s", L10n::T("profile.healthNotNearby"));
                    }
                    if (Settings::Get().devTools && !live.package.empty()) {
                        ImGuiMCP::BulletText("AI: %s", live.package.c_str());
                    }
                    if (!live.location.empty()) {
                        ImGuiMCP::BulletText("%s: %s", L10n::T("profile.location"), live.location.c_str());
                    }
                    if (it->second.installed) {
                        ImGuiMCP::BulletText("%s: %s", L10n::T("profile.source"), it->second.formText.c_str());
                    }
                }
            }
            if (member->nexusId) {
                ImGuiMCP::BulletText("%s: %u", L10n::T("profile.nexus"), *member->nexusId);
            }
            const auto bio = G::Text::MemberBio(*member);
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
            if (a_withSheet) {
                RenderSheet(a_model, a_runtime, *member);   // only exists while a member is selected, like the histories above
            }
            RenderConfirm(a_model);
        }

        // ------------------------------------------------------------ member sheet (0.3.3)
        // Only what the profile above does not show: level, attributes, skills, perks, spells.
        // Collapsed by default; while collapsed nothing is requested and nothing is read.
        const ImGuiMCP::ImVec4 kBoost{ 0.45f, 0.9f, 0.45f, 1.0f };
        bool                   sheetShowPerkAbilities = false;   // abilities a perk brings along are folded away by default

        std::string Num(float a_value) { return std::format("{:.0f}", a_value); }

        // Tooltip for the last item. Lines are wrapped, empty strings are skipped.
        struct TipLine
        {
            std::string text;
            bool        muted{ false };
        };

        void ShowTooltip(const std::string& a_title, const std::vector<TipLine>& a_lines)
        {
            if (!ImGuiMCP::IsItemHovered() || !ImGuiMCP::BeginTooltip()) {
                return;
            }
            ImGuiMCP::PushTextWrapPos(ImGuiMCP::GetFontSize() * 32.0f);
            ImGuiMCP::Text("%s", a_title.c_str());
            for (const auto& line : a_lines) {
                if (line.text.empty()) continue;
                if (line.muted) ImGuiMCP::TextColored(kMuted, "%s", line.text.c_str());
                else ImGuiMCP::TextWrapped("%s", line.text.c_str());
            }
            ImGuiMCP::PopTextWrapPos();
            ImGuiMCP::EndTooltip();
        }

        std::string SourceLine(const std::string& a_source)
        {
            return a_source.empty() ? std::string(L10n::T("sheet.tip.sourceUnknown"))
                                    : L10n::Format("sheet.tip.source", { { "plugin", a_source } });
        }

        void StatCell(const char* a_label, const Domain::StatValue& a_value, bool a_pair)
        {
            ImGuiMCP::Text("%s", a_label);
            ImGuiMCP::SameLine(150.0f);
            const auto  text  = a_pair ? Domain::FormatPair(a_value) : Domain::FormatStat(a_value);
            const float delta = Domain::Delta(a_value);
            if (!a_pair && delta > 0.5f) ImGuiMCP::TextColored(kBoost, "%s", text.c_str());
            else if (!a_pair && delta < -0.5f) ImGuiMCP::TextColored(kError, "%s", text.c_str());
            else ImGuiMCP::Text("%s", text.c_str());
            if (a_value.known) {
                ShowTooltip(a_label, { { L10n::Format("sheet.tip.stat", { { "base", Num(a_value.base) }, { "perm", Num(a_value.permanent) },
                                                                          { "cur", Num(a_value.current) } }), true } });
            }
        }

        const char* KindLabel(Domain::SpellKind a_kind)
        {
            switch (a_kind) {
                case Domain::SpellKind::Spell: return L10n::T("sheet.kind.spell");
                case Domain::SpellKind::Power: return L10n::T("sheet.kind.power");
                case Domain::SpellKind::LesserPower: return L10n::T("sheet.kind.lesserPower");
                case Domain::SpellKind::Ability: return L10n::T("sheet.kind.ability");
                case Domain::SpellKind::Shout: return L10n::T("sheet.kind.shout");
                default: return L10n::T("sheet.kind.other");
            }
        }

        std::string ResistanceName(const std::string& a_key)
        {
            return L10n::T("sheet.res." + a_key);
        }

        // ---- class (read-only label, worked out from skills, perks and spells; never saved) --------
        std::unordered_map<std::string, Domain::ClassResult> lastClass;   // UI thread only: damps flicker between refreshes

        std::string ClassName(const Domain::ClassResult& a_result)
        {
            std::string name;
            if (a_result.composite.size() == 2 && a_result.id.ends_with(".composite")) {
                name = L10n::Format("class.compose." + a_result.system, { { "a", L10n::T("class.short." + a_result.composite[0]) },
                                                                          { "b", L10n::T("class.short." + a_result.composite[1]) } });
            } else {
                name = L10n::T("class." + a_result.id);
            }
            if (!a_result.alsoTrains.empty()) {
                name = L10n::Format("class.alsoTrains", { { "name", name }, { "other", L10n::T("class." + a_result.alsoTrains) } });
            }
            return name;
        }

        void RenderClass(const Domain::MemberSheet& a_sheet)
        {
            if (a_sheet.skills.empty()) return;   // nothing readable: say nothing rather than guess
            auto&       previous = lastClass[a_sheet.memberId];
            const auto  result = Domain::Infer(a_sheet, G::ClassRulesStore::Get(), previous.id.empty() ? nullptr : &previous);
            previous = result;

            const auto name = ClassName(result);
            ImGuiMCP::Text("%s", L10n::Format("sheet.class", { { "name", name } }).c_str());
            if (result.path.size() > 1 && result.reason != "supportOverride") {
                std::string path;
                for (const auto& id : result.path) path += (path.empty() ? "" : "  ›  ") + std::string(L10n::T("class." + id));
                ImGuiMCP::SameLine();
                ImGuiMCP::TextDisabled("%s", path.c_str());
            }

            // the reasoning: why this label, and how close the nearest lines were
            std::vector<TipLine> tip;
            tip.push_back({ L10n::Format("sheet.class.reason." + result.reason, { { "name", name } }), false });
            for (const auto& e : result.evidence) {
                tip.push_back({ L10n::Format("sheet.class.tip.evidence", { { "line", L10n::T("class." + e.line) }, { "skill", Num(e.skill) },
                                                                              { "perks", std::to_string(e.perks) },
                                                                              { "score", std::format("{:.0f}", e.score * 100.0f) } }), true });
            }
            if (!result.branches.empty()) {
                std::string list;
                for (const auto& [id, n] : result.branches) list += (list.empty() ? "" : "  ·  ") + std::format("{} {}", L10n::T("class." + id), n);
                tip.push_back({ L10n::Format("sheet.class.tip.branches", { { "list", list } }), true });
            }
            if (result.lowLevel) tip.push_back({ L10n::T("sheet.class.lowLevel"), true });
            ShowTooltip(L10n::Format("sheet.class.tip.title", { { "pct", std::format("{:.0f}", result.confidence * 100.0f) } }), tip);
        }

        void PerkRow(const Domain::PerkEntry& a_perk)
        {
            std::string line = a_perk.name.empty() ? "?" : a_perk.name;
            if (a_perk.numRanks > 1) line += std::format("  {}/{}", a_perk.rank, a_perk.numRanks);
            ImGuiMCP::BulletText("%s", line.c_str());
            if (a_perk.requiredLevel > 0) {
                ImGuiMCP::SameLine();
                ImGuiMCP::TextDisabled("%s", L10n::Format("sheet.perk.req", { { "level", std::to_string(a_perk.requiredLevel) } }).c_str());
            }
            std::vector<TipLine> tip;
            tip.push_back({ a_perk.description.empty() ? std::string(L10n::T("sheet.tip.noDescription")) : a_perk.description, a_perk.description.empty() });
            if (!a_perk.tree.empty()) tip.push_back({ L10n::Format("sheet.tip.tree", { { "tree", a_perk.tree } }), true });
            if (a_perk.requiredLevel > 0) tip.push_back({ L10n::Format("sheet.tip.level", { { "level", std::to_string(a_perk.requiredLevel) } }), true });
            if (a_perk.numRanks > 1) tip.push_back({ L10n::Format("sheet.tip.rank", { { "rank", std::to_string(a_perk.rank) }, { "max", std::to_string(a_perk.numRanks) } }), true });
            if (a_perk.internal) tip.push_back({ L10n::T("sheet.tip.internal"), true });
            tip.push_back({ SourceLine(a_perk.source), true });
            ShowTooltip(a_perk.name.empty() ? "?" : a_perk.name, tip);
        }

        void SpellRow(const Domain::SpellEntry& a_spell)
        {
            ImGuiMCP::BulletText("%s", a_spell.name.c_str());
            if (a_spell.cost >= 0.0f) {
                ImGuiMCP::SameLine();
                ImGuiMCP::TextDisabled("%s", L10n::Format("sheet.spell.cost", { { "cost", Num(a_spell.cost) } }).c_str());
            }
            std::vector<TipLine> tip;
            tip.push_back({ a_spell.description.empty() ? std::string(L10n::T("sheet.tip.noDescription")) : a_spell.description, a_spell.description.empty() });
            std::string kind = KindLabel(a_spell.kind);
            if (!a_spell.school.empty()) kind += "  ·  " + a_spell.school;
            tip.push_back({ kind, true });
            if (a_spell.cost >= 0.0f) tip.push_back({ L10n::Format("sheet.spell.cost", { { "cost", Num(a_spell.cost) } }), true });
            if (a_spell.perkGranted) tip.push_back({ L10n::T("sheet.tip.perkGranted"), true });
            if (a_spell.internal) tip.push_back({ L10n::T("sheet.tip.internal"), true });
            tip.push_back({ SourceLine(a_spell.source), true });
            ShowTooltip(a_spell.name.empty() ? "?" : a_spell.name, tip);
        }

        void RenderSheetBody(const Domain::MemberSheet& a_sheet, const G::RuntimeSnapshot* a_runtime)
        {
            // source badge: never hides how old or how thin the data is
            switch (a_sheet.source) {
                case Domain::SheetSource::Live:
                    ImGuiMCP::TextColored(kBoost, "%s", L10n::T("sheet.source.live"));
                    break;
                case Domain::SheetSource::Cached: {
                    const int days = Domain::AgeDays(a_runtime ? a_runtime->today.days : 0.0f, a_sheet.capturedDay);
                    ImGuiMCP::TextColored(kWarn, "%s", L10n::Format("sheet.source.cached", { { "days", std::to_string(days) } }).c_str());
                    break;
                }
                case Domain::SheetSource::BaseOnly:
                    ImGuiMCP::TextColored(kWarn, "%s", L10n::T("sheet.source.baseOnly"));
                    break;
                case Domain::SheetSource::Unavailable:
                    ImGuiMCP::TextDisabled("%s", L10n::T("sheet.source.unavailable"));
                    return;
            }
            if (a_sheet.dead) {
                ImGuiMCP::SameLine();
                ImGuiMCP::TextColored(kError, "%s", L10n::T("sheet.dead"));
            }

            // one switch for the whole page: mods' internal helper perks and abilities
            auto&      settings = Settings::Get();
            const auto internal = Domain::CountInternal(a_sheet);
            if (internal.Total() > 0) {
                const auto label = L10n::Format("sheet.hideInternal", { { "n", std::to_string(internal.Total()) } }) + "##sheetHideInternal";
                if (ImGuiMCP::Checkbox(label.c_str(), &settings.hideInternalAbilities) && !settings.Save()) {
                    logger::warn("Member sheet: could not save the 'hide internal abilities' choice");
                }
                ShowTooltip(L10n::T("sheet.hideInternal.title"), { { L10n::T("sheet.hideInternal.help"), false } });
            }
            const bool hide = settings.hideInternalAbilities;

            // personal: level, race, sex (name, post, rank and status are in the profile above)
            ImGuiMCP::SeparatorText(L10n::T("sheet.section.personal"));
            std::string personal = a_sheet.level > 0 ? L10n::Format("sheet.level", { { "level", std::to_string(a_sheet.level) } }) : std::string("-");
            if (a_sheet.levelScaled) personal += "  " + std::string(L10n::T("sheet.levelScaled"));
            if (!a_sheet.race.empty()) personal += "  ·  " + a_sheet.race;
            if (a_sheet.sex == "female") personal += std::string("  ·  ") + L10n::T("sheet.sex.female");
            else if (a_sheet.sex == "male") personal += std::string("  ·  ") + L10n::T("sheet.sex.male");
            ImGuiMCP::Text("%s", personal.c_str());
            RenderClass(a_sheet);

            if (a_sheet.source == Domain::SheetSource::Live) {
                ImGuiMCP::SeparatorText(L10n::T("sheet.section.attributes"));
                StatCell(L10n::T("sheet.attr.health"), a_sheet.health, true);
                StatCell(L10n::T("sheet.attr.magicka"), a_sheet.magicka, true);
                StatCell(L10n::T("sheet.attr.stamina"), a_sheet.stamina, true);
                StatCell(L10n::T("sheet.attr.carry"), a_sheet.carryWeight, false);
                StatCell(L10n::T("sheet.attr.armor"), a_sheet.armor, false);
                for (const auto& [key, value] : a_sheet.resistances) {
                    StatCell(ResistanceName(key).c_str(), value, false);
                }
            }

            ImGuiMCP::SeparatorText(L10n::T("sheet.section.skills"));
            const ImGuiMCP::ImGuiTableFlags flags = ImGuiMCP::ImGuiTableFlags_Borders | ImGuiMCP::ImGuiTableFlags_RowBg;
            if (ImGuiMCP::BeginTable("##sheetSkills", 3, flags)) {
                ImGuiMCP::TableSetupColumn(L10n::T("sheet.group.combat"));
                ImGuiMCP::TableSetupColumn(L10n::T("sheet.group.stealth"));
                ImGuiMCP::TableSetupColumn(L10n::T("sheet.group.magic"));
                ImGuiMCP::TableHeadersRow();
                const std::array groups{ Domain::SkillGroup::Combat, Domain::SkillGroup::Stealth, Domain::SkillGroup::Magic };
                std::array<std::vector<const Domain::SkillEntry*>, 3> columns;
                for (std::size_t i = 0; i < groups.size(); ++i) columns[i] = Domain::SkillsOf(a_sheet, groups[i]);
                for (std::size_t row = 0; row < 6; ++row) {
                    ImGuiMCP::TableNextRow();
                    for (std::size_t col = 0; col < 3; ++col) {
                        ImGuiMCP::TableNextColumn();
                        if (row >= columns[col].size()) continue;
                        const auto& skill = *columns[col][row];
                        const auto  text  = std::format("{}  {}", skill.name.empty() ? "?" : skill.name, Domain::FormatStat(skill.value));
                        const float delta = Domain::Delta(skill.value);
                        if (delta > 0.5f) ImGuiMCP::TextColored(kBoost, "%s", text.c_str());
                        else if (delta < -0.5f) ImGuiMCP::TextColored(kError, "%s", text.c_str());
                        else ImGuiMCP::Text("%s", text.c_str());
                        if (skill.value.known) {
                            ShowTooltip(skill.name, { { L10n::Format("sheet.tip.stat", { { "base", Num(skill.value.base) }, { "perm", Num(skill.value.permanent) },
                                                                                          { "cur", Num(skill.value.current) } }), true } });
                        }
                    }
                }
                ImGuiMCP::EndTable();
            }

            // perks: skill trees first, then one trailing group for everything outside the trees.
            // The defining plugin is only ever shown in the tooltip, never on the page.
            std::vector<Domain::PerkEntry> shownPerks;
            for (const auto& perk : a_sheet.perks) {
                if (!(hide && perk.internal)) shownPerks.push_back(perk);
            }
            ImGuiMCP::SeparatorText(L10n::Format("sheet.section.perks", { { "n", std::to_string(shownPerks.size()) } }).c_str());
            if (a_sheet.perkPath == Domain::SheetPath::Record) {
                ImGuiMCP::TextColored(kMuted, "%s", L10n::T("sheet.perk.recordOnly"));
            }
            if (shownPerks.empty()) {
                ImGuiMCP::TextDisabled("%s", L10n::T("sheet.perk.none"));
            }
            for (const auto& group : Domain::GroupPerks(std::move(shownPerks))) {
                const char* heading = group.tree.empty() ? L10n::T("sheet.perk.other") : group.tree.c_str();
                ImGuiMCP::TextColored(kMuted, "%s (%d)", heading, static_cast<int>(group.perks.size()));
                for (const auto& perk : group.perks) PerkRow(perk);
            }

            // spells, powers and abilities are three separate lists
            int perkGranted = 0;
            std::vector<Domain::SpellEntry> visible;
            for (const auto& spell : a_sheet.spells) {
                if (hide && spell.internal) continue;
                if (spell.perkGranted) ++perkGranted;
                if (!spell.perkGranted || sheetShowPerkAbilities) visible.push_back(spell);
            }
            auto sections = Domain::SplitSpells(std::move(visible));
            std::size_t spellCount = 0, powerCount = 0, abilityCount = 0;
            for (const auto& s : a_sheet.spells) {
                if (hide && s.internal) continue;
                switch (s.kind) {
                    case Domain::SpellKind::Spell: ++spellCount; break;
                    case Domain::SpellKind::Power:
                    case Domain::SpellKind::LesserPower: ++powerCount; break;
                    default: ++abilityCount; break;
                }
            }

            ImGuiMCP::SeparatorText(L10n::Format("sheet.section.spells", { { "n", std::to_string(spellCount) } }).c_str());
            if (sections.spells.empty()) {
                ImGuiMCP::TextDisabled("%s", L10n::T("sheet.spell.none"));
            }
            for (const auto& group : Domain::GroupSpells(std::move(sections.spells))) {
                ImGuiMCP::TextColored(kMuted, "%s (%d)", group.school.empty() ? L10n::T("sheet.perk.other") : group.school.c_str(),
                    static_cast<int>(group.spells.size()));
                for (const auto& spell : group.spells) SpellRow(spell);
            }
            if (a_sheet.unexpandedLeveledLists > 0) {
                ImGuiMCP::TextDisabled("%s", L10n::Format("sheet.spell.leveled", { { "n", std::to_string(a_sheet.unexpandedLeveledLists) } }).c_str());
            }

            if (powerCount > 0) {
                ImGuiMCP::SeparatorText(L10n::Format("sheet.section.powers", { { "n", std::to_string(powerCount) } }).c_str());
                for (const auto& spell : sections.powers) SpellRow(spell);
            }

            ImGuiMCP::SeparatorText(L10n::Format("sheet.section.abilities", { { "n", std::to_string(abilityCount) } }).c_str());
            if (perkGranted > 0) {
                ImGuiMCP::Checkbox(L10n::Format("sheet.spell.showPerkGranted", { { "n", std::to_string(perkGranted) } }).append("##sheetPG").c_str(), &sheetShowPerkAbilities);
            }
            if (sections.abilities.empty()) {
                ImGuiMCP::TextDisabled("%s", L10n::T("sheet.spell.none"));
            }
            for (const auto& spell : sections.abilities) SpellRow(spell);

            if (!a_sheet.shouts.empty()) {
                ImGuiMCP::SeparatorText(L10n::Format("sheet.section.shouts", { { "n", std::to_string(a_sheet.shouts.size()) } }).c_str());
                for (const auto& shout : a_sheet.shouts) SpellRow(shout);
            }
        }

        // Called from RenderProfile, so it only exists while a member is selected (like the histories).
        void RenderSheet(const G::Model&, const G::RuntimeSnapshot* a_runtime, const Member& a_member)
        {
            ImGuiMCP::Spacing();
            if (!ImGuiMCP::CollapsingHeader(L10n::Label("sheet.header", "sheet").c_str())) {
                return;   // collapsed by default: no request, no read, no cost
            }
            auto& warband = G::Warband::Get();
            warband.RequestSheet(a_member.id);
            const auto sheet = warband.GetSheet(a_member.id);
            if (!sheet) {
                ImGuiMCP::TextDisabled("%s", L10n::T("sheet.loading"));
                return;
            }
            if (sheet->player) {
                ImGuiMCP::TextDisabled("%s", L10n::T("sheet.player"));
                return;
            }
            RenderSheetBody(*sheet, a_runtime);
        }

        // ------------------------------------------------------------ organisation tree
        void RenderHolder(const G::Model& a_model, const Post& a_post, const Assignment* a_holder)
        {
            const ImGuiMCP::ImGuiTreeNodeFlags leaf = ImGuiMCP::ImGuiTreeNodeFlags_Leaf | ImGuiMCP::ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiMCP::ImGuiTreeNodeFlags_SpanAvailWidth;
            if (!a_holder) {
                const auto label = std::format("{}  {}", PostName(a_post), L10n::T("org.vacant"));
                ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Text, ImGuiMCP::GetColorU32(kMuted));
                ImGuiMCP::TreeNodeEx((label + "##" + a_post.id).c_str(), leaf);
                ImGuiMCP::PopStyleColor();
                return;
            }
            const auto label = std::format("{}  {}", PostName(a_post), G::Text::MemberName(a_model, a_holder->member));
            ImGuiMCP::ImGuiTreeNodeFlags flags = leaf;
            if (a_holder->member == selectedMember) {
                flags |= ImGuiMCP::ImGuiTreeNodeFlags_Selected;
            }
            ImGuiMCP::TreeNodeEx((label + "##" + a_post.id + "." + a_holder->member).c_str(), flags);
            if (ImGuiMCP::IsItemClicked()) {
                Select(a_holder->member);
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
            }
            // v0.25: the unit's station, its own or inherited (grey)
            std::string inherited;
            if (a_model.hasState) {
                if (const auto own = UnitStationOf(a_model.state, a_unit.id); !own.empty()) {
                    label += "  ·  " + StationName(a_model, own);
                } else if (const auto from = ResolveUnitStation(a_model.roster, a_model.state, a_unit.id)) {
                    inherited = "·  " + StationName(a_model, from->station);
                }
            }
            // a click on the row selects the unit; the arrow (or a double click) opens it
            ImGuiMCP::ImGuiTreeNodeFlags flags = ImGuiMCP::ImGuiTreeNodeFlags_OpenOnArrow | ImGuiMCP::ImGuiTreeNodeFlags_OpenOnDoubleClick;
            if (a_depth < 2) {
                flags |= ImGuiMCP::ImGuiTreeNodeFlags_DefaultOpen;
            }
            if (a_unit.id == selectedUnit) {
                flags |= ImGuiMCP::ImGuiTreeNodeFlags_Selected;
            }
            const bool open = ImGuiMCP::TreeNodeEx((label + "##unit." + a_unit.id).c_str(), flags);
            if (ImGuiMCP::IsItemClicked() && !ImGuiMCP::IsItemToggledOpen()) {
                SelectUnit(a_unit.id);
            }
            if (!inherited.empty()) {
                ImGuiMCP::SameLine();
                ImGuiMCP::TextDisabled("%s", inherited.c_str());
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

        // Unit panel (v0.25): shown instead of the profile when a unit row is selected.
        void RenderUnitPanel(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime)
        {
            const auto* unit = a_model.roster.FindUnit(selectedUnit);
            if (!unit) {
                selectedUnit.clear();
                ImGuiMCP::TextDisabled("%s", L10n::T("profile.selectHint"));
                RenderConfirm(a_model);
                return;
            }
            ImGuiMCP::SeparatorText(UnitName(*unit).c_str());
            const auto* chief = a_model.posts.ChiefOf(unit->id);
            ImGuiMCP::BulletText("%s: %s", L10n::T("unit.panel.chief"), chief ? MemberName(*chief).c_str() : L10n::T("org.vacant"));
            const auto count = a_model.posts.CountOf(unit->id);
            ImGuiMCP::BulletText("%s: %d/%d", L10n::T("unit.panel.headcount"), count.filled, count.total);

            const auto  own = UnitStationOf(a_model.state, unit->id);
            const auto  from = ResolveUnitStation(a_model.roster, a_model.state, unit->id);
            std::string line;
            if (!own.empty()) {
                line = StationName(a_model, own);
            } else if (from) {
                const auto* source = a_model.roster.FindUnit(from->unit);
                line = L10n::Format("unit.panel.inherited", { { "station", StationName(a_model, from->station) }, { "unit", source ? UnitName(*source) : from->unit } });
            } else {
                line = L10n::T("unit.panel.noStation");
            }
            ImGuiMCP::BulletText("%s: %s", L10n::T("unit.panel.station"), line.c_str());

            if (a_model.hasState) {
                const auto& stations = a_model.state.stations;
                if (stations.empty()) {
                    ImGuiMCP::TextDisabled("%s", L10n::T("station.noneYet"));
                } else {
                    const int options = static_cast<int>(stations.size()) + 1;   // 0 = inherit (root: none)
                    if (unitStationChoice < 0 || unitStationChoice >= options) {
                        unitStationChoice = 0;
                        for (int i = 1; i < options; ++i) {
                            if (stations[i - 1].id == own) unitStationChoice = i;
                        }
                    }
                    const auto label = [&](int i) {
                        return i > 0 ? stations[i - 1].name : std::string(L10n::T(unit->parent.empty() ? "station.none" : "station.inherit"));
                    };
                    ImGuiMCP::SetNextItemWidth(220.0f);
                    if (ImGuiMCP::BeginCombo("##unitStation", label(unitStationChoice).c_str())) {
                        for (int i = 0; i < options; ++i) {
                            if (ImGuiMCP::Selectable((label(i) + "##us" + std::to_string(i)).c_str(), i == unitStationChoice)) {
                                unitStationChoice = i;
                            }
                        }
                        ImGuiMCP::EndCombo();
                    }
                    ImGuiMCP::SameLine();
                    if (ImGuiMCP::Button(L10n::Label("action.setStation", "setStation").c_str())) {
                        Stage(a_model, a_runtime, SetUnitStationCmd{ unit->id, unitStationChoice > 0 ? stations[unitStationChoice - 1].id : std::string{} });
                    }
                }
                ImGuiMCP::TextDisabled("%s", L10n::T("unit.panel.hint"));
            }
            RenderConfirm(a_model);
        }

        // Members in the warband without a post: listed under the tree so they can be selected and reassigned.
        void RenderUnassigned(const G::Model& a_model)
        {
            std::vector<const Member*> list;
            for (const auto& m : a_model.roster.members) {
                if (m.status == MemberStatus::Active && !m.isPlayer && !a_model.posts.PostOf(m.id)) {
                    list.push_back(&m);
                }
            }
            std::ranges::stable_sort(list, [&](const Member* a, const Member* b) { return a_model.ranks.EtiquetteLess(*a, *b); });
            const auto label = L10n::Format("org.unassignedList", { { "n", std::to_string(list.size()) } });
            if (!ImGuiMCP::TreeNodeEx((label + "##unassigned").c_str(), ImGuiMCP::ImGuiTreeNodeFlags_DefaultOpen | ImGuiMCP::ImGuiTreeNodeFlags_SpanAvailWidth)) {
                return;
            }
            if (list.empty()) {
                ImGuiMCP::TextDisabled("%s", L10n::T("org.unassignedNone"));
            }
            for (const auto* m : list) {
                ImGuiMCP::ImGuiTreeNodeFlags flags = ImGuiMCP::ImGuiTreeNodeFlags_Leaf | ImGuiMCP::ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiMCP::ImGuiTreeNodeFlags_SpanAvailWidth;
                if (m->id == selectedMember) {
                    flags |= ImGuiMCP::ImGuiTreeNodeFlags_Selected;
                }
                const auto text = MemberName(*m) + "  " + RankText(a_model, *m);
                ImGuiMCP::TreeNodeEx((text + "##un." + m->id).c_str(), flags);
                if (ImGuiMCP::IsItemClicked()) {
                    Select(m->id);
                }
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
            RenderUnassigned(*model);
            ImGuiMCP::TableNextColumn();
            if (!selectedUnit.empty()) {
                RenderUnitPanel(*model, runtime.get());
            } else {
                RenderProfile(*model, runtime.get());
            }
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
            if (member.status != MemberStatus::Active && member.status != MemberStatus::Left) {
                continue;   // members who have not joined are on the Candidates page
            }
            auto lower = MemberName(member);
            std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (filter.empty() || lower.find(filter) != std::string::npos || member.id.find(filter) != std::string::npos) {
                list.push_back(&member);
            }
        }
        const ImGuiMCP::ImGuiTableFlags flags = ImGuiMCP::ImGuiTableFlags_Borders | ImGuiMCP::ImGuiTableFlags_RowBg | ImGuiMCP::ImGuiTableFlags_Resizable |
                                                ImGuiMCP::ImGuiTableFlags_Sortable;
        if (ImGuiMCP::BeginTable("##roster", 5, flags)) {
            const ImGuiMCP::ImGuiTableColumnFlags noSort = ImGuiMCP::ImGuiTableColumnFlags_NoSort;
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.name"), 0, 0.0f, 0);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.post"), noSort, 0.0f, 1);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.rank"), ImGuiMCP::ImGuiTableColumnFlags_DefaultSort, 0.0f, 2);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.unit"), 0, 0.0f, 3);
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.status"), noSort, 0.0f, 4);
            ImGuiMCP::TableHeadersRow();

            int  sortColumn = 2;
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
                const auto* a = model->posts.PostOf(a_member->id);
                const auto* post = a ? model->roster.FindPost(a->post) : nullptr;
                const auto  it = post ? unitOrder.find(post->unit) : unitOrder.end();
                return it == unitOrder.end() ? 1 << 20 : it->second * 100 + (post->chief ? 0 : 1 + post->order);
            };
            std::ranges::stable_sort(list, [&](const Member* a, const Member* b) {
                if (sortColumn == 0) {
                    return MemberName(*a) < MemberName(*b);
                }
                if (sortColumn == 3) {
                    const int ka = unitKey(a), kb = unitKey(b);
                    return ka != kb ? ka < kb : model->ranks.EtiquetteLess(*a, *b);
                }
                return model->ranks.EtiquetteLess(*a, *b);
            });
            if (descending) {
                std::ranges::reverse(list);
            }
            for (const auto* member : list) {
                ImGuiMCP::TableNextRow();
                ImGuiMCP::TableNextColumn();
                if (ImGuiMCP::Selectable((MemberName(*member) + "##row." + member->id).c_str(), member->id == selectedMember)) {
                    Select(member->id);
                }
                const auto* a = model->posts.PostOf(member->id);
                const auto* post = a ? model->roster.FindPost(a->post) : nullptr;
                const auto* unit = post ? model->roster.FindUnit(post->unit) : nullptr;
                ImGuiMCP::TableNextColumn();
                if (post) {
                    ImGuiMCP::Text("%s", PostName(*post).c_str());
                } else {
                    ImGuiMCP::TextDisabled("%s", L10n::T("post.unassigned"));
                }
                ImGuiMCP::TableNextColumn();
                ImGuiMCP::Text("%s", RankText(*model, *member).c_str());
                ImGuiMCP::TableNextColumn();
                ImGuiMCP::Text("%s", unit ? UnitName(*unit).c_str() : "-");
                ImGuiMCP::TableNextColumn();
                RenderStatus(StatusOf(*member, runtime.get(), model.get()));
            }
            ImGuiMCP::EndTable();
        }
        ImGuiMCP::Spacing();
        RenderProfile(*model, runtime.get(), true);   // 0.3.3: true adds the collapsed attributes section
    }

    const std::string& SelectedMemberId()
    {
        return selectedMember;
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
        // DOC-01: static copy of the Warband Regulations (book record SW_RegulationsBook)
        if (ImGuiMCP::Button(L10n::Label("orders.takeRegulations", "takeRegulations").c_str())) {
            G::Items::GiveRegulationsBook();
        }
        ImGuiMCP::SameLine();
        ImGuiMCP::TextDisabled("%s", L10n::T("orders.takeRegulations.hint"));
        ImGuiMCP::Spacing();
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

    // ------------------------------------------------------------ candidates (META-01, HR-05)
    namespace
    {
        char candidateFilter[64] = "";
        bool candidatesFollowersOnly = false;
        bool candidatesFemaleOnly = true;
        bool candidatesAll = false;   // all named NPCs, not only followers and mod NPCs

        std::string MakeId(const G::Model& a_model, const G::Candidates::Candidate& a_c)
        {
            return MakeMemberId(a_model.roster, a_c.englishName.empty() ? a_c.name : a_c.englishName, a_c.localId);
        }

        // Existing member (preset or enlisted) whose forms include this NPC.
        const Member* MemberFor(const G::Model& a_model, const G::Candidates::Candidate& a_c)
        {
            for (const auto& m : a_model.roster.members) {
                for (const auto& f : m.forms) {
                    std::string a = f.plugin, b = a_c.plugin;
                    std::ranges::transform(a, a.begin(), [](unsigned char x) { return static_cast<char>(std::tolower(x)); });
                    std::ranges::transform(b, b.begin(), [](unsigned char x) { return static_cast<char>(std::tolower(x)); });
                    if (a == b && f.localId == a_c.localId) {
                        return &m;
                    }
                }
            }
            return nullptr;
        }

        void CandidateRow(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime, const G::Candidates::Candidate& a_c)
        {
            const auto* member = MemberFor(a_model, a_c);
            ImGuiMCP::TableNextRow();
            ImGuiMCP::TableNextColumn();
            ImGuiMCP::Text("%s", a_c.name.c_str());
            if (!a_c.englishName.empty() && a_c.englishName != a_c.name) {
                ImGuiMCP::SameLine();
                ImGuiMCP::TextDisabled("%s", a_c.englishName.c_str());
            }
            ImGuiMCP::TableNextColumn();
            ImGuiMCP::Text("%s", a_c.race.c_str());
            ImGuiMCP::TableNextColumn();
            ImGuiMCP::TextDisabled("%s", a_c.form.c_str());
            ImGuiMCP::TableNextColumn();
            std::string tags;
            if (a_c.follower) tags += L10n::T("cand.tag.follower");
            if (a_c.nearby) tags += std::string(tags.empty() ? "" : " ") + L10n::T("cand.tag.nearby");
            if (member && member->status == MemberStatus::NotJoined && !member->plannedPost.empty()) {
                if (const auto* post = a_model.roster.FindPost(member->plannedPost)) {
                    tags += std::string(tags.empty() ? "" : " ") + L10n::Format("cand.planned.post", { { "post", PostName(*post) } });
                }
            }
            ImGuiMCP::Text("%s", tags.c_str());
            ImGuiMCP::TableNextColumn();
            if (member && member->status == MemberStatus::Active) {
                ImGuiMCP::TextDisabled("%s", L10n::T("cand.inWarband"));
            } else if (member) {
                if (ImGuiMCP::SmallButton((std::string(L10n::T("action.enlist")) + "##c" + a_c.form).c_str())) {
                    Select(member->id);
                    Stage(a_model, a_runtime, EnlistCmd{ member->id, std::nullopt, "advanced" });
                }
            } else if (ImGuiMCP::SmallButton((std::string(L10n::T("action.enlist")) + "##c" + a_c.form).c_str())) {
                Member m;
                m.id = MakeId(a_model, a_c);
                m.name = a_c.name;
                m.bio = L10n::Format("cand.bio", { { "plugin", a_c.plugin } });
                if (auto ref = FormRef::Parse(a_c.form)) {
                    m.forms.push_back(*ref);
                }
                Select(m.id);
                Stage(a_model, a_runtime, EnlistCmd{ "", m, "advanced" });
            }
        }
    }

    namespace
    {
        // Members who have not joined (imported from a plan, or discharged before v0.25 planning): planned post + Enlist.
        void RenderPlanned(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime)
        {
            std::vector<const Member*> list;
            for (const auto& m : a_model.roster.members) {
                if (m.status == MemberStatus::NotJoined && !m.isPlayer) {
                    list.push_back(&m);
                }
            }
            ImGuiMCP::SeparatorText(L10n::Format("cand.planned.title", { { "n", std::to_string(list.size()) } }).c_str());
            if (list.empty()) {
                ImGuiMCP::TextDisabled("%s", L10n::T("cand.planned.none"));
                return;
            }
            const ImGuiMCP::ImGuiTableFlags flags = ImGuiMCP::ImGuiTableFlags_Borders | ImGuiMCP::ImGuiTableFlags_RowBg | ImGuiMCP::ImGuiTableFlags_Resizable;
            if (!ImGuiMCP::BeginTable("##planned", 5, flags)) {
                return;
            }
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.name"));
            ImGuiMCP::TableSetupColumn(L10n::T("cand.col.planned"));
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.rank"));
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.status"));
            ImGuiMCP::TableSetupColumn("");
            ImGuiMCP::TableHeadersRow();
            for (const auto* m : list) {
                ImGuiMCP::TableNextRow();
                ImGuiMCP::TableNextColumn();
                if (ImGuiMCP::Selectable((MemberName(*m) + "##pl." + m->id).c_str(), m->id == selectedMember)) {
                    Select(m->id);
                }
                ImGuiMCP::TableNextColumn();
                const auto* post = m->plannedPost.empty() ? nullptr : a_model.roster.FindPost(m->plannedPost);
                if (post) {
                    const bool vacant = a_model.posts.HoldersOf(post->id).size() < static_cast<std::size_t>(post->slots);
                    const auto text = PostLabel(a_model, *post, false);
                    vacant ? ImGuiMCP::Text("%s", text.c_str()) : ImGuiMCP::TextColored(kMuted, "%s  %s", text.c_str(), L10n::T("cand.planned.occupied"));
                } else {
                    ImGuiMCP::TextDisabled("%s", L10n::T("cand.planned.noPost"));
                }
                ImGuiMCP::TableNextColumn();
                ImGuiMCP::Text("%s", RankText(a_model, *m).c_str());
                ImGuiMCP::TableNextColumn();
                RenderStatus(StatusOf(*m, a_runtime));
                ImGuiMCP::TableNextColumn();
                ImGuiMCP::TextDisabled("%s", L10n::T("cand.joinHint"));
            }
            ImGuiMCP::EndTable();
        }
    }

    void __stdcall Candidates()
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
        RenderPlanned(*model, runtime.get());

        G::Candidates::RequestScan();
        const auto list = G::Candidates::Get();

        // crosshair target
        float ago = 0.0f;
        if (const auto target = G::Candidates::LastTargeted(&ago)) {
            ImGuiMCP::SeparatorText(L10n::T("cand.target"));
            if (ImGuiMCP::BeginTable("##target", 5, ImGuiMCP::ImGuiTableFlags_SizingStretchProp)) {
                CandidateRow(*model, runtime.get(), *target);
                ImGuiMCP::EndTable();
            }
            ImGuiMCP::TextDisabled("%s", L10n::Format("cand.targetAgo", { { "s", std::to_string(static_cast<int>(ago)) } }).c_str());
        } else {
            ImGuiMCP::TextDisabled("%s", L10n::T("cand.targetHint"));
        }

        ImGuiMCP::SeparatorText(L10n::T("cand.title"));
        ImGuiMCP::SetNextItemWidth(220.0f);
        ImGuiMCP::InputTextWithHint("##candFilter", L10n::T("cand.filter"), candidateFilter, sizeof(candidateFilter));
        ImGuiMCP::SameLine();
        ImGuiMCP::Checkbox(L10n::Label("cand.followersOnly", "candF").c_str(), &candidatesFollowersOnly);
        ImGuiMCP::SameLine();
        ImGuiMCP::Checkbox(L10n::Label("cand.femaleOnly", "candW").c_str(), &candidatesFemaleOnly);
        ImGuiMCP::SameLine();
        ImGuiMCP::Checkbox(L10n::Label("cand.all", "candA").c_str(), &candidatesAll);

        std::string filter = candidateFilter;
        std::ranges::transform(filter, filter.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        int shown = 0;
        const ImGuiMCP::ImGuiTableFlags flags = ImGuiMCP::ImGuiTableFlags_Borders | ImGuiMCP::ImGuiTableFlags_RowBg | ImGuiMCP::ImGuiTableFlags_Resizable |
                                                ImGuiMCP::ImGuiTableFlags_ScrollY;
        if (ImGuiMCP::BeginTable("##candidates", 5, flags, ImGuiMCP::ImVec2{ 0.0f, 460.0f })) {
            ImGuiMCP::TableSetupColumn(L10n::T("roster.col.name"));
            ImGuiMCP::TableSetupColumn(L10n::T("cand.col.race"));
            ImGuiMCP::TableSetupColumn(L10n::T("cand.col.source"));
            ImGuiMCP::TableSetupColumn(L10n::T("cand.col.tags"));
            ImGuiMCP::TableSetupColumn("");
            ImGuiMCP::TableHeadersRow();
            for (const auto& c : list->items) {
                if (!candidatesAll && !c.follower && !c.modDefined) continue;
                if (candidatesFollowersOnly && !c.follower) continue;
                if (candidatesFemaleOnly && !c.female) continue;
                if (!filter.empty()) {
                    auto hay = c.name + " " + c.englishName + " " + c.plugin + " " + c.form;
                    std::ranges::transform(hay, hay.begin(), [](unsigned char x) { return static_cast<char>(std::tolower(x)); });
                    if (hay.find(filter) == std::string::npos) continue;
                }
                ++shown;
                CandidateRow(*model, runtime.get(), c);
            }
            ImGuiMCP::EndTable();
        }
        ImGuiMCP::TextDisabled("%s", L10n::Format("cand.count", { { "n", std::to_string(shown) }, { "total", std::to_string(list->items.size()) } }).c_str());
        RenderConfirm(*model);
    }
    // ------------------------------------------------------------ stations (v0.25)
    namespace
    {
        char        newStationName[128] = "";
        std::string newStationDefault;   // last default copied into the name field
        std::string renamingStation;     // row that shows the rename field
        char        renameBuffer[128] = "";

        void CopyText(char* a_buffer, std::size_t a_size, const std::string& a_text)
        {
            std::size_t n = std::min(a_text.size(), a_size - 1);
            while (n > 0 && n < a_text.size() && (static_cast<unsigned char>(a_text[n]) & 0xC0) == 0x80) {
                --n;   // do not cut a UTF-8 sequence
            }
            std::memcpy(a_buffer, a_text.data(), n);
            a_buffer[n] = '\0';
        }

        struct StationCount
        {
            int posted{ 0 };
            int duty{ 0 };
        };

        // Active members (installed, not fallen) resolving to each station: posted there / following the Commander.
        std::unordered_map<std::string, StationCount> CountStations(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime)
        {
            std::unordered_map<std::string, StationCount> counts;
            for (const auto& st : a_model.state.stations) {
                for (const auto& id : MembersAt(a_model.roster, a_model.state, st.id)) {
                    const auto* live = RuntimeOf(a_runtime, id);
                    if (a_runtime && (!live || !live->installed || live->presence == G::Presence::Dead)) {
                        continue;
                    }
                    if (live && live->exempt) {
                        continue;   // exempt from stations: she is not really there
                    }
                    (live && live->teammate ? counts[st.id].duty : counts[st.id].posted) += 1;
                }
            }
            return counts;
        }

        // Hover list of a station: who lives there right now (posted) and who is out with the Commander.
        void StationMembersTooltip(const G::Model& a_model, const G::RuntimeSnapshot* a_runtime, const std::string& a_station)
        {
            std::vector<const Member*> list;
            for (const auto& id : MembersAt(a_model.roster, a_model.state, a_station)) {
                const auto* live = RuntimeOf(a_runtime, id);
                if (a_runtime && (!live || !live->installed || live->presence == G::Presence::Dead || live->exempt)) {
                    continue;
                }
                list.push_back(a_model.roster.FindMember(id));
            }
            std::ranges::stable_sort(list, [&](const Member* a, const Member* b) { return a_model.ranks.EtiquetteLess(*a, *b); });
            if (!ImGuiMCP::BeginTooltip()) {
                return;
            }
            ImGuiMCP::Text("%s", L10n::Format("stations.members.title", { { "n", std::to_string(list.size()) } }).c_str());
            ImGuiMCP::Separator();
            if (list.empty()) {
                ImGuiMCP::TextDisabled("%s", L10n::T("stations.members.none"));
            }
            constexpr std::size_t kMax = 24;
            for (std::size_t i = 0; i < list.size() && i < kMax; ++i) {
                const auto* m = list[i];
                const auto* live = RuntimeOf(a_runtime, m->id);
                const auto* a = a_model.posts.PostOf(m->id);
                const auto* post = a ? a_model.roster.FindPost(a->post) : nullptr;
                const auto  where = post ? PostLabel(a_model, *post, false) : std::string(L10n::T("post.unassigned"));
                const auto  line = std::format("{}  -  {}", MemberName(*m), where);
                if (live && live->teammate) {
                    ImGuiMCP::TextColored(kMuted, "%s  (%s)", line.c_str(), L10n::T("stations.members.duty"));
                } else {
                    ImGuiMCP::Text("%s", line.c_str());
                }
            }
            if (list.size() > kMax) {
                ImGuiMCP::TextDisabled("%s", L10n::Format("stations.members.more", { { "n", std::to_string(list.size() - kMax) } }).c_str());
            }
            ImGuiMCP::EndTooltip();
        }
    }

    void __stdcall Stations()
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
        ImGuiMCP::TextWrapped("%s", L10n::T("stations.hint"));
        ImGuiMCP::Spacing();

        // new station: the name follows the current location until the player edits it
        const std::string def = runtime ? (runtime->playerLocation.empty() ? runtime->playerCell : runtime->playerLocation) : std::string{};
        if ((newStationName[0] == '\0' || newStationDefault == newStationName) && def != newStationName) {
            CopyText(newStationName, sizeof(newStationName), def);
        }
        newStationDefault = def;
        ImGuiMCP::SetNextItemWidth(260.0f);
        ImGuiMCP::InputTextWithHint("##newStation", L10n::T("stations.name"), newStationName, sizeof(newStationName));
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(L10n::Label("stations.create", "stCreate").c_str())) {
            StationPlace place;
            if (runtime) {
                place.location = runtime->playerLocation;
                place.cell = runtime->playerCell;
            }
            Stage(*model, runtime.get(), CreateStationCmd{ newStationName, place });
        }
        ImGuiMCP::Spacing();

        const auto& stations = model->state.stations;
        if (stations.empty()) {
            ImGuiMCP::TextDisabled("%s", L10n::T("stations.empty"));
            RenderConfirm(*model);
            return;
        }
        const auto  counts = CountStations(*model, runtime.get());
        const auto* root = RootUnit(model->roster);
        const auto  hq = root ? UnitStationOf(model->state, root->id) : std::string{};

        const ImGuiMCP::ImGuiTableFlags flags = ImGuiMCP::ImGuiTableFlags_Borders | ImGuiMCP::ImGuiTableFlags_RowBg | ImGuiMCP::ImGuiTableFlags_Resizable;
        if (ImGuiMCP::BeginTable("##stations", 5, flags)) {
            ImGuiMCP::TableSetupColumn(L10n::T("stations.col.name"));
            ImGuiMCP::TableSetupColumn(L10n::T("stations.col.place"));
            ImGuiMCP::TableSetupColumn(L10n::T("stations.col.units"));
            ImGuiMCP::TableSetupColumn(L10n::T("stations.col.members"));
            ImGuiMCP::TableSetupColumn(L10n::T("stations.col.actions"));
            ImGuiMCP::TableHeadersRow();
            for (const auto& st : stations) {
                ImGuiMCP::TableNextRow();
                ImGuiMCP::TableNextColumn();
                // the whole row is the hover target (overlap allowed: the buttons in the last column still work)
                ImGuiMCP::Selectable((st.name + "##stn." + st.id).c_str(), false, ImGuiMCP::ImGuiSelectableFlags_SpanAllColumns | ImGuiMCP::ImGuiSelectableFlags_AllowOverlap);
                if (ImGuiMCP::IsItemHovered() && renamingStation != st.id) {
                    StationMembersTooltip(*model, runtime.get(), st.id);
                }
                if (st.id == hq) {
                    ImGuiMCP::SameLine();
                    ImGuiMCP::TextDisabled("%s", L10n::T("stations.hq"));
                }
                ImGuiMCP::TableNextColumn();
                const auto place = st.location.empty() ? st.cell : (st.cell.empty() || st.cell == st.location ? st.location : st.location + " (" + st.cell + ")");
                ImGuiMCP::Text("%s", place.empty() ? "-" : place.c_str());
                ImGuiMCP::TableNextColumn();
                std::string units;
                for (const auto& [unitId, stationId] : model->state.unitStations) {
                    if (stationId != st.id) continue;
                    const auto* unit = model->roster.FindUnit(unitId);
                    units += (units.empty() ? "" : L10n::T("list.separator")) + (unit ? UnitName(*unit) : unitId);
                }
                ImGuiMCP::TextWrapped("%s", units.empty() ? "-" : units.c_str());
                ImGuiMCP::TableNextColumn();
                const auto it = counts.find(st.id);
                const auto c = it == counts.end() ? StationCount{} : it->second;
                ImGuiMCP::Text("%s", L10n::Format("stations.count", { { "posted", std::to_string(c.posted) }, { "duty", std::to_string(c.duty) } }).c_str());
                ImGuiMCP::TableNextColumn();
                if (renamingStation == st.id) {
                    ImGuiMCP::SetNextItemWidth(160.0f);
                    ImGuiMCP::InputText(("##rename." + st.id).c_str(), renameBuffer, sizeof(renameBuffer));
                    ImGuiMCP::SameLine();
                    if (ImGuiMCP::SmallButton((std::string(L10n::T("stations.renameOk")) + "##ok." + st.id).c_str())) {
                        Stage(*model, runtime.get(), RenameStationCmd{ st.id, renameBuffer });
                        renamingStation.clear();
                    }
                    ImGuiMCP::SameLine();
                    if (ImGuiMCP::SmallButton((std::string(L10n::T("stations.cancel")) + "##cancel." + st.id).c_str())) {
                        renamingStation.clear();
                    }
                    continue;
                }
                if (ImGuiMCP::SmallButton((std::string(L10n::T("stations.move")) + "##move." + st.id).c_str())) {
                    StationPlace here;
                    if (runtime) {
                        here.location = runtime->playerLocation;
                        here.cell = runtime->playerCell;
                    }
                    Stage(*model, runtime.get(), MoveStationCmd{ st.id, here });
                }
                ImGuiMCP::SameLine();
                if (ImGuiMCP::SmallButton((std::string(L10n::T("stations.rename")) + "##rename." + st.id).c_str())) {
                    renamingStation = st.id;
                    CopyText(renameBuffer, sizeof(renameBuffer), st.name);
                }
                ImGuiMCP::SameLine();
                if (ImGuiMCP::SmallButton((std::string(L10n::T("stations.remove")) + "##remove." + st.id).c_str())) {
                    Stage(*model, runtime.get(), RemoveStationCmd{ st.id });
                }
                ImGuiMCP::SameLine();
                if (ImGuiMCP::SmallButton((std::string(L10n::T("stations.goto")) + "##goto." + st.id).c_str())) {
                    G::Warband::Get().GoToStation(st.id);
                }
            }
            ImGuiMCP::EndTable();
        }
        ImGuiMCP::Spacing();
        ImGuiMCP::TextDisabled("%s", L10n::T("stations.unitHint"));
        RenderConfirm(*model);
    }
}
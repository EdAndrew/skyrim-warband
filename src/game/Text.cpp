#include "game/Text.h"

#include "core/Settings.h"
#include "domain/Names.h"
#include "domain/RankSystem.h"
#include "domain/Stations.h"
#include "l10n/Localization.h"

namespace SW::Game::Text
{
    using namespace Domain;

    namespace
    {
        std::string Chinese(int n)
        {
            static const char* digits[] = { "零", "一", "二", "三", "四", "五", "六", "七", "八", "九" };
            if (n <= 0 || n > 9999) {
                return std::to_string(n);
            }
            static const char* units[] = { "", "十", "百", "千" };
            std::string out;
            bool        zero = false;
            const int   d[4] = { n / 1000, n / 100 % 10, n / 10 % 10, n % 10 };
            bool        started = false;
            for (int i = 0; i < 4; ++i) {
                if (d[i] == 0) {
                    zero = started;
                    continue;
                }
                if (zero) {
                    out += digits[0];
                    zero = false;
                }
                if (!(i == 2 && d[i] == 1 && !started)) {  // 十一 instead of 一十一
                    out += digits[d[i]];
                }
                out += units[3 - i];
                started = true;
            }
            return out;
        }

        // Resolves an order / issue argument to display text.
        std::string ArgValue(const Model& a_model, const std::string& a_key, const std::string& a_value)
        {
            if (a_key == "member" || a_key == "displaced") {
                return MemberName(a_model, a_value);
            }
            if (a_key == "post" || a_key == "fromPost") {
                return PostFullName(a_model, a_value);
            }
            if (a_key == "rank" || a_key == "fromRank") {
                return RankTitle(a_model, a_value);
            }
            // v0.25 stations
            if (a_key == "station" || a_key == "fromStation") {
                const auto* station = FindStation(a_model.state, a_value);
                return station ? station->name : a_value;
            }
            if (a_key == "unit" || a_key == "hqUnit") {
                const auto* unit = a_model.roster.FindUnit(a_value);
                return unit ? UnitName(*unit) : a_value;
            }
            if (a_key == "unitList" || a_key == "memberList") {
                std::string out;
                std::size_t start = 0;
                while (start <= a_value.size()) {
                    const auto end = a_value.find(',', start);
                    const auto id = a_value.substr(start, end == std::string::npos ? std::string::npos : end - start);
                    const auto* unit = a_key == "unitList" ? a_model.roster.FindUnit(id) : nullptr;
                    const auto  text = a_key == "unitList" ? (unit ? UnitName(*unit) : id) : MemberName(a_model, id);
                    out += (out.empty() ? "" : L10n::T("list.separator")) + text;
                    if (end == std::string::npos) break;
                    start = end + 1;
                }
                return out;
            }
            if (a_key == "mode" || a_key == "fromMode") {
                return L10n::T("mode." + a_value);
            }
            if ((a_key == "members" || a_key == "unassigned") && !a_value.empty() && !std::isdigit(static_cast<unsigned char>(a_value[0]))) {
                std::string out;
                std::size_t start = 0;
                while (start <= a_value.size()) {
                    const auto end = a_value.find(',', start);
                    const auto id = a_value.substr(start, end == std::string::npos ? std::string::npos : end - start);
                    out += (out.empty() ? "" : L10n::T("list.separator")) + MemberName(a_model, id);
                    if (end == std::string::npos) break;
                    start = end + 1;
                }
                return out;
            }
            return a_value;
        }

        Args Resolve(const Model& a_model, const Args& a_args)
        {
            std::string name;
            std::string stationName;
            std::string planZh;
            for (const auto& [k, v] : a_args) {
                if (k == "name") name = v;
                if (k == "stationName") stationName = v;
                if (k == "planZh") planZh = v;
            }
            Args out;
            for (const auto& [k, v] : a_args) {
                if (k == "member" && !name.empty() && !a_model.roster.FindMember(v)) {
                    out.emplace_back(k, name);   // new member, not in the roster yet
                } else if (k == "station" && !stationName.empty() && !FindStation(a_model.state, v)) {
                    out.emplace_back(k, stationName);   // station removed later (or not created yet in a preview)
                } else if (k == "plan" && IsChinese() && !planZh.empty()) {
                    out.emplace_back(k, planZh);
                } else {
                    out.emplace_back(k, ArgValue(a_model, k, v));
                }
            }
            return out;
        }
    }

    bool IsChinese() { return L10n::CurrentCode().starts_with("zh"); }

    // Inline Chinese text (plan files) wins in a Chinese interface; otherwise the lang data.json entry or the English text.
    std::string MemberName(const Member& a_member)
    {
        return IsChinese() && !a_member.nameZh.empty() ? a_member.nameZh : L10n::Data("member." + a_member.id + ".name", a_member.name);
    }

    std::string MemberTitle(const Member& a_member)
    {
        return IsChinese() && !a_member.titleZh.empty() ? a_member.titleZh : L10n::Data("member." + a_member.id + ".title", a_member.title);
    }

    std::string MemberBio(const Member& a_member)
    {
        return IsChinese() && !a_member.bioZh.empty() ? a_member.bioZh : L10n::Data("member." + a_member.id + ".bio", a_member.bio);
    }

    std::string MemberName(const Model& a_model, std::string_view a_id)
    {
        const auto* m = a_model.roster.FindMember(std::string(a_id));
        return m ? MemberName(*m) : std::string(a_id);
    }

    std::string UnitName(const Unit& a_unit)
    {
        if (!a_unit.nameZh.empty()) {   // renamed by a plan: the lang entry names the generic unit
            return IsChinese() ? a_unit.nameZh : a_unit.name;
        }
        return L10n::Data("unit." + a_unit.id + ".name", a_unit.name);
    }

    std::string PostName(const Post& a_post)
    {
        if (!a_post.nameZh.empty()) {
            return IsChinese() ? a_post.nameZh : a_post.name;
        }
        return L10n::Data("post." + a_post.id + ".name", a_post.name);
    }

    std::string PostFullName(const Model& a_model, std::string_view a_post)
    {
        const auto* post = a_model.roster.FindPost(std::string(a_post));
        if (!post) {
            return std::string(a_post);
        }
        const auto* unit = a_model.roster.FindUnit(post->unit);
        if (!unit || post->unit == "hq") {
            return PostName(*post);
        }
        return L10n::Format("post.full", { { "post", PostName(*post) }, { "unit", UnitName(*unit) } });
    }

    std::string RankTitle(const RankDef& a_rank) { return L10n::T(RankSystem::TitleKey(a_rank.code)); }

    std::string RankTitle(const Model& a_model, std::string_view a_code)
    {
        const auto* r = a_model.roster.FindRank(std::string(a_code));
        return r ? RankTitle(*r) : std::string(a_code);
    }

    std::string Date(const GameDate& a_date)
    {
        static const char* kSettings[] = { "sMonthJanuary", "sMonthFebruary", "sMonthMarch", "sMonthApril", "sMonthMay", "sMonthJune",
            "sMonthJuly", "sMonthAugust", "sMonthSeptember", "sMonthOctober", "sMonthNovember", "sMonthDecember" };
        std::string month = std::to_string(a_date.month + 1);
        if (a_date.month >= 0 && a_date.month < 12) {
            if (auto* gmst = RE::GameSettingCollection::GetSingleton()) {
                if (auto* s = gmst->GetSetting(kSettings[a_date.month]); s && s->GetString() && *s->GetString()) {
                    month = s->GetString();
                }
            }
        }
        return L10n::Format("date.format", { { "day", std::to_string(a_date.day) }, { "month", month }, { "year", std::to_string(a_date.year) } });
    }

    std::string OrderNumber(int a_number)
    {
        return L10n::Format("order.number", { { "n", std::to_string(a_number) }, { "cn", Chinese(a_number) } });
    }

    std::string OrderText(const Model& a_model, OrderKind a_kind, const Args& a_args)
    {
        auto key = "order." + std::string(Names::ToName(a_kind));
        if ((a_kind == OrderKind::SetUnitStation || a_kind == OrderKind::SetMemberStation) &&
            std::ranges::none_of(a_args, [](const auto& a) { return a.first == "station"; })) {
            key += ".clear";   // back to the inherited station
        }
        if (a_kind == OrderKind::Enlist && std::ranges::any_of(a_args, [](const auto& a) { return a.first == "post"; })) {
            key = "order.enlistPost";   // she takes up her planned post
        }
        if (a_kind == OrderKind::Enlist) {
            const auto source = std::ranges::find(a_args, "source", &Args::value_type::first);
            if (source != a_args.end() && !source->second.empty()) {
                key += "." + source->second;   // order.enlist.dialogue / order.enlistPost.advanced ...
            }
        }
        const auto resolved = Resolve(a_model, a_args);
        auto       text = L10n::Format(key, resolved);
        for (std::size_t i = 0; i < a_args.size(); ++i) {
            if (a_args[i].first == "displaced") {
                text += L10n::Format("order.displaced", { { "member", MemberName(a_model, a_args[i].second) } });
            } else if (a_args[i].first == "unassigned" && !a_args[i].second.empty()) {
                text += L10n::Format("order.unassignedList", { { "members", resolved[i].second } });
            }
        }
        // v0.25 stations: optional sentences
        for (const auto& [k, v] : resolved) {
            if (k == "hqUnit") {
                text += L10n::Format("order.createStation.hq", { { "unit", v } });
            } else if (k == "unitList") {
                text += L10n::Format("order.removeStation.units", { { "units", v } });
            } else if (k == "memberList") {
                text += L10n::Format("order.removeStation.members", { { "members", v } });
            }
        }
        return text;
    }

    std::string OrderText(const Model& a_model, const Order& a_order) { return OrderText(a_model, a_order.kind, a_order.args); }

    std::string IssueText(const Model& a_model, const CommandIssue& a_issue) { return L10n::Format(a_issue.key, Resolve(a_model, a_issue.args)); }
}
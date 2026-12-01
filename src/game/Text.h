#pragma once

#include "domain/Commands.h"
#include "domain/State.h"
#include "game/Warband.h"

// Localized display text for domain objects (names, ranks, dates, orders, command issues).
// Used by the UI and by HUD notifications. Read-only; safe on the UI thread with a model snapshot.
namespace SW::Game::Text
{
    [[nodiscard]] bool        IsChinese();   // the interface language is Chinese: inline Chinese texts are shown
    [[nodiscard]] std::string MemberName(const Domain::Member& a_member);
    [[nodiscard]] std::string MemberTitle(const Domain::Member& a_member);
    [[nodiscard]] std::string MemberBio(const Domain::Member& a_member);
    [[nodiscard]] std::string MemberName(const Model& a_model, std::string_view a_id);
    [[nodiscard]] std::string UnitName(const Domain::Unit& a_unit);
    [[nodiscard]] std::string PostName(const Domain::Post& a_post);
    [[nodiscard]] std::string PostFullName(const Model& a_model, std::string_view a_post);  // "Director, Intelligence Office" / "军情部部长"
    [[nodiscard]] std::string RankTitle(const Domain::RankDef& a_rank);
    [[nodiscard]] std::string RankTitle(const Model& a_model, std::string_view a_code);

    [[nodiscard]] std::string Date(const Domain::GameDate& a_date);   // month names from the game's own settings (sMonthJanuary...)
    [[nodiscard]] std::string OrderNumber(int a_number);              // "Order No. 2" / "第二号令"
    [[nodiscard]] std::string OrderText(const Model& a_model, Domain::OrderKind a_kind, const Domain::Args& a_args);
    [[nodiscard]] std::string OrderText(const Model& a_model, const Domain::Order& a_order);
    [[nodiscard]] std::string IssueText(const Model& a_model, const Domain::CommandIssue& a_issue);
}
#pragma once

// 0.3.3 class inference: a read-only label for what a follower is good at, worked out from her skills,
// perks and known spells. Pure and data-driven on purpose: the rules (systems, lines, branches, thresholds,
// hybrids, tags) are plain data (data/.../classes.json), the algorithm has no game dependency and is
// fully unit tested. It never touches the save, orders, posts or ranks.
//
// Layering: system -> line -> branch. The finest layer that is backed by enough evidence wins; when the
// evidence at one layer is balanced the label stays one layer up. See docs/22.

#include <array>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "domain/MemberSheet.h"

namespace SW::Domain
{
    struct ClassParams
    {
        float minSkill{ 25.0f };          // a skill below this does not count at all
        float enterSystem{ 0.10f };       // below this the member is a plain adventurer
        float enterLine{ 0.18f };         // a line must reach this to be named
        float margin{ 0.15f };            // lead needed over the runner-up
        float perkMargin{ 0.15f };        // perk lead that breaks a tie
        float perkSaturation{ 0.5f };     // owning this share of a tree counts as fully specialised
        float perkBonus{ 0.2f };          // perks only ADD up to this share to the skill score, they never subtract
        int   branchMinEvidence{ 3 };     // evidence needed to go one layer deeper
        float branchRatio{ 1.6f };        // best branch vs the next one
        float branchShare{ 0.5f };        // best branch share of all branch evidence
        float supportMin{ 50.0f };        // support skill needed to override
        float supportLead{ 20.0f };       // how far it must exceed every non-support skill
        float hysteresis{ 0.03f };        // the previous line keeps this bonus so labels do not flicker
    };

    struct ClassBranch
    {
        std::string              id;
        std::vector<std::string> evidence;   // tree:<skill> | perkTag:<tag>[@<skill>] | spellTag:<tag>
    };

    struct ClassLine
    {
        std::string                                      id;
        std::string                                      system;
        std::vector<std::pair<std::string, float>>       skills;     // skill key -> weight
        bool                                             support{ false };
        std::vector<ClassBranch>                         branches;
    };

    struct ClassHybrid
    {
        std::vector<std::string> of;   // two line ids, or two system ids
        std::string              id;
    };

    struct ClassTop
    {
        std::string              id;
        std::string              system;    // set: this many balanced lines inside one system
        std::vector<std::string> systems;   // set: one strong line in each of these systems
        int                      minLines{ 0 };
        float                    minScore{ 0.5f };
        float                    maxSpread{ 0.25f };
    };

    struct PerkTagRule
    {
        std::string              tag;
        std::vector<std::string> editorIds;   // substring of the perk's EditorID (case-insensitive)
        std::vector<std::string> keywords;    // substring of its name or description (case-insensitive)
    };

    struct ClassRules
    {
        ClassParams              params;
        std::vector<std::string> systems;
        std::vector<ClassLine>   lines;
        std::vector<ClassHybrid> hybrids;
        std::vector<ClassTop>    tops;
        std::vector<PerkTagRule> perkTags;
    };

    // Everything the inference reads. Built from a MemberSheet by BuildClassInput.
    struct ClassInput
    {
        std::array<float, kSkillCount> skill{};       // current value, 0 when unknown
        std::array<int, kSkillCount>   perkCount{};   // owned perks per skill tree (internal helpers excluded)
        std::array<int, kSkillCount>   treeSize{};    // all perks of that tree, 0 = unknown
        std::unordered_map<std::string, int> perkTags;    // "fire" and "fire@destruction"
        std::unordered_map<std::string, int> spellTags;   // "fire", "heal", ...
        int                                  level{ 0 };
    };

    struct ClassEvidence
    {
        std::string line;
        float       score{ 0.0f };
        float       skill{ 0.0f };      // the line's main skill value
        int         perks{ 0 };         // perks owned in the line's main tree
    };

    // reason codes are language independent; the page turns them into text with ui.json templates
    //   insufficient | systemOnly | dominant | specific | perkTieBreak | balancedUp | hybrid | hybridNamed | top | supportOverride
    struct ClassResult
    {
        std::string              id;                  // node that names the member, e.g. "fire", "archmage", "adventurer"
        std::vector<std::string> path;                // coarse -> fine, e.g. mage, destruction, fire
        std::vector<std::string> composite;           // two line ids when the name is composed (illusion + destruction)
        std::string              alsoTrains;          // second line id when no named hybrid exists
        std::string              reason;
        std::string              system;
        std::string              line;
        float                    confidence{ 0.0f };
        bool                     lowLevel{ false };   // level <= 8 and nothing above 40: the label will change as she grows
        std::vector<ClassEvidence>                          evidence;     // best three lines
        std::vector<std::pair<std::string, int>>            branches;     // the winning line's branch evidence, descending
    };

    // ---- tags ---------------------------------------------------------------------------------
    // Perk tags from EditorID, name and description. Fills PerkEntry::tags.
    [[nodiscard]] std::vector<std::string> TagsForPerk(const PerkEntry& a_perk, const ClassRules& a_rules);

    // ---- inference ----------------------------------------------------------------------------
    [[nodiscard]] ClassInput  BuildClassInput(const MemberSheet& a_sheet);
    // a_previous (optional) damps flicker: the line it named keeps a small bonus.
    [[nodiscard]] ClassResult Infer(const ClassInput& a_input, const ClassRules& a_rules, const ClassResult* a_previous = nullptr);
    [[nodiscard]] ClassResult Infer(const MemberSheet& a_sheet, const ClassRules& a_rules, const ClassResult* a_previous = nullptr);

    // Index 0..17 of a skill key, -1 when unknown.
    [[nodiscard]] int SkillIndexOf(std::string_view a_key);
}

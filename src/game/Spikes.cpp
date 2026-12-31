#include "game/Spikes.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <mutex>
#include <numeric>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "game/GameForms.h"
#include "domain/ClassInference.h"
#include "game/ClassRulesStore.h"
#include "game/MemberSheetReader.h"
#include "game/Text.h"
#include "game/Warband.h"

namespace SW::Spikes
{
    namespace
    {
        std::mutex              lock;
        std::vector<std::string> dialogueProbeLines;
        bool                     probesInstalled = false;

        void ProbeLog(std::string a_line)
        {
            logger::info("[dev] {}", a_line);
            const std::scoped_lock l(lock);
            dialogueProbeLines.push_back(std::move(a_line));
            // 0.3.2: a DUMP can emit ~50 lines on its own, so keep a wider window than the 0.3.1 cap.
            if (dialogueProbeLines.size() > 200) {
                dialogueProbeLines.erase(dialogueProbeLines.begin(), dialogueProbeLines.begin() + 50);
            }
        }

        // S-34: the EDID list is only a probe checklist, NOT a truth table. Missing IDs are expected
        // (and are the reason we also enumerate the real TESQuest form array as a control).
        std::vector<std::string> QuestProbeEDIDs()
        {
            std::vector<std::string> ids;
            for (int i = 101; i <= 106; ++i) ids.push_back(std::format("MQ{}", i));
            for (int i = 0; i <= 6; ++i) ids.push_back(std::format("C{:02d}", i));
            for (int i = 1; i <= 7; ++i) ids.push_back(std::format("MG{:02d}", i));
            for (int i = 0; i <= 9; ++i) ids.push_back(std::format("TG{:02d}", i));
            for (int i = 1; i <= 10; ++i) ids.push_back(std::format("DB{:02d}", i));
            return ids;
        }

        struct MarkerRow
        {
            std::uint32_t form;
            std::string   name;
            bool          visible;
            bool          canTravel;
            bool          showAllHidden;
            float         x;
            float         y;
            float         z;
            double        dist2;
        };
    }

    // 0.3.3: the event-sink probes (S-31 topic, S-32 gold, S-33 menus, S-35 discovery, S-36 INFO counting) are gone.
    // Their questions were answered and implemented in DialogueWatch / FeeWaiver / IntelWatch, and they ran on the
    // engine's dialogue threads: reading MenuTopicManager and actor names there broke the project's own rule that an
    // event thread only looks at plain values (docs/17 P1-3), and each event wrote a log line synchronously, about
    // 15 lines a second for the whole session (see docs/23). What remains are button-driven DUMP probes that run as
    // SKSE tasks on the main thread and never register a listener.
    void InstallDialogueProbes()
    {
        if (probesInstalled) return;
        probesInstalled = true;
        logger::info("Developer probes ready (button-driven DUMP only, no event listeners)");
    }

    std::string DialogueProbeText()
    {
        const std::scoped_lock l(lock);
        if (dialogueProbeLines.empty()) {
            return "Nothing yet. Press DUMP quests, DUMP markers, DUMP sheet or DUMP classes; results appear here and in SkyrimWarband.log.";
        }
        std::string out;
        for (const auto& line : dialogueProbeLines) out += line + "\n";
        return out;
    }

    void ClearDialogueProbes()
    {
        const std::scoped_lock l(lock);
        dialogueProbeLines.clear();
    }

    void MarkDialogueProbe(std::string a_note)
    {
        // A marker is just a labelled line in the log (and on the page) so a DUMP can be matched to what the
        // tester was doing: "near", "far", "teleported". It reads nothing from the game and registers nothing.
        ProbeLog(std::format("MARK {}", a_note));
    }

    void DumpQuests()
    {
        const auto  ids = QuestProbeEDIDs();
        std::size_t found = 0;
        std::string notFound;
        for (const auto& edid : ids) {
            auto* quest = RE::TESForm::LookupByEditorID<RE::TESQuest>(edid);
            if (!quest) {
                if (!notFound.empty()) notFound += ",";
                notFound += edid;
                continue;
            }
            ++found;
            ProbeLog(std::format(
                "S-34: quest={} form=0x{:08X} stage={} current={} active={} running={} completed={} enabled={}",
                edid, quest->GetFormID(), quest->GetCurrentStageID(), quest->currentStage,
                quest->IsActive() ? 1 : 0, quest->IsRunning() ? 1 : 0,
                quest->IsCompleted() ? 1 : 0, quest->IsEnabled() ? 1 : 0));
        }
        if (!notFound.empty()) {
            ProbeLog(std::format("S-34: NOTFOUND ({}) {}", ids.size() - found, notFound));
        }

        // Control group: how many quests are actually loaded and how many have a non-empty EditorID.
        // If this is zero, "MQ101 not found" means the EDID table is empty, not that stages are unreadable.
        std::size_t quests = 0;
        std::size_t named = 0;
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            for (auto* quest : data->GetFormArray<RE::TESQuest>()) {
                if (!quest) continue;
                ++quests;
                const char* edid = quest->GetFormEditorID();
                if (edid && *edid) {
                    ++named;
                    if (named <= 12) {
                        ProbeLog(std::format("S-34: enum form=0x{:08X} edid={} stage={}",
                            quest->GetFormID(), edid, quest->GetCurrentStageID()));
                    }
                }
            }
        }
        ProbeLog(std::format("S-34: summary queried={} found={} quests={} named={} edidTable={}",
            ids.size(), found, quests, named, named > 0 ? "ok" : "empty"));
    }

    void DumpMarkers()
    {
        auto*       player = RE::PlayerCharacter::GetSingleton();
        const auto  playerPos = player ? player->GetPosition() : RE::NiPoint3{ 0.0f, 0.0f, 0.0f };

        std::vector<MarkerRow> rows;
        std::size_t            formArrayRefs = 0;
        std::size_t            runtimeRefs = 0;
        std::size_t            markers = 0;
        std::size_t            visible = 0;
        std::size_t            canTravel = 0;

        // Control group (S-35 in-game finding, 2026-12-05): GetFormArray<TESObjectREFR>() is EMPTY
        // in this build (refs=0), because runtime references live in loaded cells, not the data
        // handler's form arrays. Keep the count so the finding stays visible in the log.
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            for (auto* refr : data->GetFormArray<RE::TESObjectREFR>()) {
                if (refr) ++formArrayRefs;
            }
        }

        auto collect = [&](RE::TESObjectREFR* refr) {
            auto* extra = refr->extraList.GetByType<RE::ExtraMapMarker>();
            if (!extra || !extra->mapData) return;
            ++markers;
            auto*       map = extra->mapData;
            const bool  isVisible = map->flags.any(RE::MapMarkerData::Flag::kVisible);
            const bool  isTravel = map->flags.any(RE::MapMarkerData::Flag::kCanTravelTo);
            const bool  isHidden = map->flags.any(RE::MapMarkerData::Flag::kShowAllHidden);
            if (isVisible) ++visible;
            if (isTravel) ++canTravel;
            const auto  pos = refr->GetPosition();
            const double dx = pos.x - playerPos.x;
            const double dy = pos.y - playerPos.y;
            const double dz = pos.z - playerPos.z;
            const char* n = map->locationName.GetFullName();
            std::string name = (n && *n) ? n : "-";
            if (name == "-") {
                if (const char* d = refr->GetDisplayFullName(); d && *d) name = d;
            }
            rows.push_back({ refr->GetFormID(), std::move(name), isVisible, isTravel, isHidden,
                             pos.x, pos.y, pos.z, dx * dx + dy * dy + dz * dz });
        };

        // Real path: iterate references in currently attached cells. This is local to the player's
        // loaded grid, which is exactly what a "nearest undiscovered place" Provider needs.
        if (auto* tes = RE::TES::GetSingleton()) {
            tes->ForEachReference([&](RE::TESObjectREFR* refr) {
                if (refr) {
                    ++runtimeRefs;
                    collect(refr);
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
        } else {
            ProbeLog("S-35: no TES singleton");
        }

        // Complement: MapMenu carries the game's own GLOBAL discovered-marker list while the world
        // map is open. This is the cleanest source for an "already discovered" set.
        if (auto* ui = RE::UI::GetSingleton()) {
            if (auto menu = ui->GetMenu<RE::MapMenu>()) {
                if (auto* rd = menu->GetRuntimeData2()) {
                    const auto count = static_cast<std::uint32_t>(rd->mapMarkers.size());
                    ProbeLog(std::format("S-35: menu markers={}", count));
                    for (std::uint32_t i = 0; i < count && i < 10; ++i) {
                        const auto& m = rd->mapMarkers[i];
                        const char* n = m.fullName ? m.fullName->GetFullName() : nullptr;
                        ProbeLog(std::format("S-35: menu[{}] name='{}' type={} door={} form=0x{:08X}",
                            i, (n && *n) ? n : "-", m.type, m.door, m.form ? m.form->GetFormID() : 0));
                    }
                }
            } else {
                ProbeLog("S-35: menu=closed (open the world map, then DUMP markers again)");
            }
        }

        // First 40 in form-array order + the 10 nearest to the player; de-duplicate before printing.
        std::vector<std::size_t> nearest(rows.size());
        std::iota(nearest.begin(), nearest.end(), 0);
        std::sort(nearest.begin(), nearest.end(),
            [&](std::size_t a, std::size_t b) { return rows[a].dist2 < rows[b].dist2; });
        std::vector<std::size_t> chosen;
        for (std::size_t i = 0; i < rows.size() && i < 40; ++i) chosen.push_back(i);
        for (std::size_t k = 0; k < nearest.size() && k < 10; ++k) {
            if (std::find(chosen.begin(), chosen.end(), nearest[k]) == chosen.end()) {
                chosen.push_back(nearest[k]);
            }
        }
        for (auto i : chosen) {
            const auto& r = rows[i];
            ProbeLog(std::format(
                "S-35: refr=0x{:08X} name='{}' visible={} canTravel={} showAllHidden={} pos=({:.0f},{:.0f},{:.0f}) dist={:.0f}",
                r.form, r.name, r.visible ? 1 : 0, r.canTravel ? 1 : 0, r.showAllHidden ? 1 : 0,
                r.x, r.y, r.z, std::sqrt(r.dist2)));
        }
        ProbeLog(std::format("S-35: summary formArrayRefs={} runtimeRefs={} markers={} visible={} canTravel={} printed={}",
            formArrayRefs, runtimeRefs, markers, visible, canTravel, chosen.size()));
    }

    void DumpSheet(std::string a_member)
    {
        if (a_member.empty()) {
            ProbeLog("S-37: select a member in the roster first, then press DUMP sheet");
            return;
        }
        // RE:: objects are read on the main thread only; the page button runs on the render thread.
        SKSE::GetTaskInterface()->AddTask([id = std::move(a_member)]() {
            float today = 0.0f;
            if (auto* calendar = RE::Calendar::GetSingleton()) today = calendar->GetDaysPassed();
            ProbeLog(std::format("S-37: ---- DUMP sheet member={} day={:.2f} ----", id, today));
            const auto target = Game::Warband::Get().SheetTarget(id);
            for (auto& line : Game::MemberSheetReader::Diagnose(id, target, today)) {
                ProbeLog(std::move(line));
            }
        });
    }

    void DumpClasses()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            const auto model = Game::Warband::Get().GetModel();
            if (!model) {
                ProbeLog("S-44: no model yet");
                return;
            }
            float today = 0.0f;
            if (auto* calendar = RE::Calendar::GetSingleton()) today = calendar->GetDaysPassed();
            const auto& rules = Game::ClassRulesStore::Get();
            ProbeLog(std::format("S-44: ---- DUMP classes day={:.2f} rules: {} systems, {} lines ----", today, rules.systems.size(), rules.lines.size()));
            int count = 0;
            for (const auto& member : model->roster.members) {
                if (member.isPlayer || member.status != Domain::MemberStatus::Active) continue;
                const auto sheet = Game::MemberSheetReader::Collect(member.id, Game::Warband::Get().SheetTarget(member.id), today);
                const auto cls = Domain::Infer(sheet, rules);
                std::string path;
                for (const auto& id : cls.path) path += (path.empty() ? "" : "/") + id;
                std::string top;
                for (const auto& e : cls.evidence) top += std::format("{}{}={:.2f}(sk {:.0f},pk {})", top.empty() ? "" : " ", e.line, e.score, e.skill, e.perks);
                std::string branches;
                for (const auto& [id, n] : cls.branches) branches += std::format("{}{}={}", branches.empty() ? "" : ",", id, n);
                ProbeLog(std::format("S-44: {} lv={} src={} -> {} [{}] conf={:.2f}{} top=[{}] branches=[{}]", Game::Text::MemberName(*model, member.id),
                    sheet.level, static_cast<int>(sheet.source), path, cls.reason, cls.confidence, cls.lowLevel ? " lowLevel" : "", top, branches));
                ++count;
            }
            ProbeLog(std::format("S-44: ---- {} member(s) ----", count));
        });
    }
}

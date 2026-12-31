#pragma once

#include <string>

// Developer probes. Installed after kDataLoaded only when settings.json has devTools=true,
// and shown on the Developer Tools page. They never run in a shipped build.
//   0.3.1: S-31 topic selection, S-32 gold transfers, S-33 menu timeline  -- REMOVED in 0.3.3 (event listeners).
//   0.3.2: S-34 quest state, S-35 map markers, S-36 dialogue capacity     -- DUMP kept, listeners REMOVED.
//   0.3.3: S-37..S-41 member sheet (attributes, perks, spells, offline reads, cost).
namespace SW::Spikes
{
    // Since 0.3.3 this registers nothing: it only marks the probes as ready. See Spikes.cpp.
    void InstallDialogueProbes();
    [[nodiscard]] std::string DialogueProbeText();
    void ClearDialogueProbes();
    void MarkDialogueProbe(std::string a_note);

    // S-34: snapshot main/faction quest stages. Called from the Developer Tools page.
    void DumpQuests();
    // S-35: snapshot map-marker refs and their visibility / travel flags.
    void DumpMarkers();
    // S-37..S-41: read the selected roster member every independent way and log the comparison.
    void DumpSheet(std::string a_member);
    // S-44: infer the class of every active roster member and log it, for a one-pass review.
    void DumpClasses();
}

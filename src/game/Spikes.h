#pragma once

#include <string>

// v0.31 developer probes (S-31 topic selection, S-32 gold transfers).
// Installed only when devTools is on and shown on the Developer Tools page.
namespace SW::Spikes
{
    void InstallDialogueProbes();
    [[nodiscard]] std::string DialogueProbeText();
    void ClearDialogueProbes();
    void MarkDialogueProbe(std::string a_note);
}

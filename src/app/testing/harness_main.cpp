// harness_main — e2e harness entry (MM-T01 bootstrap). Boots JUCE GUI on the
// message thread, runs every juce::UnitTest instance (JUCE self-registers
// UnitTest subclasses at static init — QA suite files in tests/e2e/ simply
// add UnitTest subclasses; no CMake edits needed), exits with the number of
// failed checks. Run with --show-window for a visible manual smoke.
#include <cstdio>

#include "AppHarness.h"

#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/app/ShellModel.h"

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceScope;

    const bool showWindow = argc > 1 && juce::String(argv[1]) == "--show-window";
    if (showWindow)
    {
        // Manual smoke: launch the shell visibly for a few seconds.
        auto shell = mm::app::ShellWindow::create(true);
        const double end = juce::Time::getCurrentTime().toMilliseconds() + 4000.0;
        while (juce::Time::getCurrentTime().toMilliseconds() < end)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
        return 0;
    }

    // Optional offline assertion hook (AC-AM-026 substrate): when MM_OFFLINE=1
    // is set, the analyze/e2e stages run under the "no network" persona. The
    // full analyze-flow offline gate closes in MM-T32; the purity guard is the
    // structural half of AC-AM-027 (CI-enforced).
    if (juce::SystemStats::getEnvironmentVariable("MM_OFFLINE", {}).getIntValue() == 1)
        std::printf("[harness] MM_OFFLINE=1 — offline persona active\n");

    return mm::harness::runUnitTests("mm-e2e");
}

// mm-e2e harness bootstrap (docs/PLAN.md R-2: JUCE UnitTest-based in-process
// harness driving the command registry and querying components by
// ComponentID — the native form of the testid convention).
//
// Bootstrap scope (MM-T01): prove the substrate — the shell builds off-screen,
// the stub panel registered from src/ui/shell (NOT src/app) appears by
// componentID, and the CommandRegistry is drivable. The full e2e suite lands
// in tests/e2e/ as QA drops files in (globbed by src/app/CMakeLists.txt,
// suite card MM-T32).
#pragma once
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

namespace mm::harness
{
    // Run every registered juce::UnitTest in the given category on the
    // message thread; returns the number of failed checks (exit-code shape
    // proven by the equinox-dpeq probe targets).
    int runUnitTests(const juce::String& category = "mm-e2e");
} // namespace mm::harness

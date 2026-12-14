#pragma once
// Alert thresholds (spec OQ-10 — proceed-on-default, PLAN §1). MVP ships these
// in a config file (src/store/config/thresholds.defaults.json); settings-table
// override arrives with MM-T08, alert-engine consumption with MM-T15a.
#include <juce_core/juce_core.h>

namespace mm::store
{
    struct ThresholdConfig
    {
        // OQ-10 defaults: Loud/Quiet chip at integrated >= target + loudDeltaLU
        // / <= target - quietDeltaLU; Clip chip at TP >= clipDbtp; colored
        // Bass/Sub values at band |delta| >= bandDriftDb vs album band mean.
        double loudDeltaLU = 1.5;
        double quietDeltaLU = 1.5;
        double clipDbtp = -0.3;
        double bandDriftDb = 3.0;
    };

    // Compiled-in defaults (fallback when the config file is absent/invalid).
    [[nodiscard]] ThresholdConfig thresholdDefaults();

    // Shipped default JSON text (also written as the config file).
    [[nodiscard]] const char* defaultThresholdsJsonText();

    // Parse a thresholds config file; invalid/missing file -> defaults
    // (never fails the scan flow on config problems).
    [[nodiscard]] ThresholdConfig loadThresholdConfig(const juce::File& file);

    [[nodiscard]] ThresholdConfig parseThresholdsJson(const juce::String& jsonText,
                                                      bool* okOut = nullptr);
} // namespace mm::store

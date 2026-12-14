// Thresholds config scaffold test (OQ-10 defaults; label "unit").
// Exit code == number of failed checks.
#include <cmath>
#include <cstdio>

#include <juce_core/juce_core.h>

#include "mm/store/Thresholds.h"

namespace
{
    int failures = 0;

    void check(bool ok, const char* what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what);
            ++failures;
        }
    }

    bool nearly(double a, double b) { return std::abs(a - b) < 1e-9; }
} // namespace

int main()
{
    using mm::store::ThresholdConfig;

    // Compiled defaults == OQ-10 recommended values.
    const auto def = mm::store::thresholdDefaults();
    check(nearly(def.loudDeltaLU, 1.5), "OQ-10 loudDeltaLU default 1.5");
    check(nearly(def.quietDeltaLU, 1.5), "OQ-10 quietDeltaLU default 1.5");
    check(nearly(def.clipDbtp, -0.3), "OQ-10 clipDbtp default -0.3");
    check(nearly(def.bandDriftDb, 3.0), "OQ-10 bandDriftDb default 3.0");

    // Shipped config file parses to the same values.
    bool okFile = false;
    const juce::File cfg{ juce::String{ MM_STORE_CONFIG_DIR }
                          + "/thresholds.defaults.json" };
    if (cfg.existsAsFile())
    {
        const auto parsed = mm::store::parseThresholdsJson(cfg.loadFileAsString(), &okFile);
        check(okFile, "config file parses");
        check(nearly(parsed.loudDeltaLU, def.loudDeltaLU), "file loudDeltaLU");
        check(nearly(parsed.quietDeltaLU, def.quietDeltaLU), "file quietDeltaLU");
        check(nearly(parsed.clipDbtp, def.clipDbtp), "file clipDbtp");
        check(nearly(parsed.bandDriftDb, def.bandDriftDb), "file bandDriftDb");
    }
    else
    {
        check(false, "shipped config file present");
    }

    // Overridden value round-trips; missing key keeps default.
    const auto custom = mm::store::parseThresholdsJson(
        R"({ "loudDeltaLU": 2.0, "clipDbtp": -1.0 })");
    check(nearly(custom.loudDeltaLU, 2.0), "override loudDeltaLU");
    check(nearly(custom.clipDbtp, -1.0), "override clipDbtp");
    check(nearly(custom.bandDriftDb, 3.0), "missing key keeps default");

    // Garbage input falls back to defaults (never fails the flow).
    const auto junk = mm::store::parseThresholdsJson("not json at all");
    check(nearly(junk.clipDbtp, -0.3), "garbage -> defaults");

    // Missing file falls back to defaults.
    const auto missing = mm::store::loadThresholdConfig(
        juce::File{ "Z:/definitely/not/here/thresholds.json" });
    check(nearly(missing.bandDriftDb, 3.0), "missing file -> defaults");

    std::printf("thresholds-config: %d failure(s)\n", failures);
    return failures;
}

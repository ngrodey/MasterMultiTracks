#include "mm/store/Thresholds.h"

#include <juce_core/juce_core.h>

namespace mm::store
{
    ThresholdConfig thresholdDefaults()
    {
        return ThresholdConfig{}; // struct initialisers ARE the OQ-10 defaults
    }

    const char* defaultThresholdsJsonText()
    {
        return R"JSON({
  "_comment": "OQ-10 alert thresholds (docs/specs/00-index.md). Loud/Quiet: integrated >= target +/- delta LU. Clip: TP dBTP floor. Band drift: |band dB| vs album band mean.",
  "loudDeltaLU": 1.5,
  "quietDeltaLU": 1.5,
  "clipDbtp": -0.3,
  "bandDriftDb": 3.0
}
)JSON";
    }

    ThresholdConfig parseThresholdsJson(const juce::String& jsonText, bool* okOut)
    {
        juce::var parsed = juce::JSON::parse(jsonText);
        auto* object = parsed.getDynamicObject();
        if (object == nullptr)
        {
            if (okOut != nullptr)
                *okOut = false;
            return thresholdDefaults();
        }

        auto cfg = thresholdDefaults();
        auto getDouble = [object](const juce::String& key, double fallback)
        {
            const juce::var v = object->getProperty(key);
            const bool numeric = v.isInt() || v.isInt64() || v.isDouble(); // JUCE 9: no isNumber()
            return numeric ? static_cast<double>(v) : fallback;
        };
        cfg.loudDeltaLU = getDouble("loudDeltaLU", cfg.loudDeltaLU);
        cfg.quietDeltaLU = getDouble("quietDeltaLU", cfg.quietDeltaLU);
        cfg.clipDbtp = getDouble("clipDbtp", cfg.clipDbtp);
        cfg.bandDriftDb = getDouble("bandDriftDb", cfg.bandDriftDb);

        if (okOut != nullptr)
            *okOut = true;
        return cfg;
    }

    ThresholdConfig loadThresholdConfig(const juce::File& file)
    {
        if (!file.existsAsFile())
            return thresholdDefaults();
        return parseThresholdsJson(file.loadFileAsString());
    }
} // namespace mm::store

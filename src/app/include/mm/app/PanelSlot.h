#pragma once
// PanelSlot — extension point shipped by MM-T01 (docs/PLAN.md §2): the shell
// exposes named slots; feature lanes contribute panels (and their componentIDs
// for the harness, pattern "<area>-<component>-<element>") from their own
// targets. The shell assembles registered panels into slots at window build
// time — adding a panel never touches src/app (DONE criterion: "stub panel
// appears without touching src/app").
#include <functional>
#include <memory>
#include <vector>

#include <juce_core/juce_core.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace mm::app
{
    enum class PanelSlot
    {
        titleActions,
        leftRail,
        mainCenter,
        detailsSide,
        bottomBar,
    };

    [[nodiscard]] inline const char* panelSlotName(PanelSlot slot)
    {
        switch (slot)
        {
            case PanelSlot::titleActions: return "title-actions";
            case PanelSlot::leftRail:     return "left-rail";
            case PanelSlot::mainCenter:   return "main-center";
            case PanelSlot::detailsSide:  return "details-side";
            case PanelSlot::bottomBar:    return "bottom-bar";
        }
        return "unknown";
    }

    struct PanelDescriptor
    {
        juce::String id;      // becomes the panel component's ComponentID
        PanelSlot slot;
        juce::String title;
        std::function<std::unique_ptr<juce::Component>()> factory;
    };

    class PanelSlotRegistry
    {
    public:
        static PanelSlotRegistry& instance()
        {
            static PanelSlotRegistry r;
            return r;
        }

        void registerPanel(PanelDescriptor panel)
        {
            jassert(panel.id.isNotEmpty() && panel.factory != nullptr);
            for (const auto& p : panels)
                jassert(p.id != panel.id); // duplicate id = lane collision
            panels.push_back(std::move(panel));
        }

        [[nodiscard]] std::vector<PanelDescriptor> panelsFor(PanelSlot slot) const
        {
            std::vector<PanelDescriptor> out;
            for (const auto& p : panels)
                if (p.slot == slot)
                    out.push_back(p);
            return out;
        }

        [[nodiscard]] std::vector<PanelDescriptor> all() const { return panels; }

    private:
        PanelSlotRegistry() = default;

        std::vector<PanelDescriptor> panels;
    };
} // namespace mm::app

// Demo stub registration — lives in the UI lane's shell target, NOT src/app
// (PLAN §2 extension points: "feature lanes register commands/panels via
// static registrars in their own targets"). Force-linked into shell targets
// via mm_link_feature /WHOLEARCHIVE (root CMakeLists).
#include <atomic>
#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/app/CommandRegistry.h"
#include "mm/app/PanelSlot.h"
#include "mm/app/RegisterFeature.h"
#include "mm/ui/shell/StubDemoPanel.h"

namespace mm::ui::shell
{
    namespace
    {
        std::atomic<int> pingCount{ 0 };

        class StubDemoPanel : public juce::Component
        {
        public:
            StubDemoPanel()
            {
                label.setText("stub panel — registered from src/ui/shell (MM-T01)",
                              juce::dontSendNotification);
                label.setJustificationType(juce::Justification::centred);
                addAndMakeVisible(label);
            }

            void resized() override { label.setBounds(getLocalBounds()); }

        private:
            juce::Label label;
        };
    } // namespace

    int stubDemoPingCount() { return pingCount.load(); }

    void registerStubDemoFeature()
    {
        app::PanelSlotRegistry::instance().registerPanel({
            "ui-shell-stub-demo",
            app::PanelSlot::mainCenter,
            "Demo stub (MM-T01 scaffold)",
            [] { return std::make_unique<StubDemoPanel>(); },
        });

        app::CommandRegistry::instance().registerCommand({
            "app-demo-ping",
            "Demo: ping the stub panel",
            "demo",
            [] { pingCount.fetch_add(1); },
        });
    }

    MM_REGISTER_FEATURE(registerStubDemoFeature)
} // namespace mm::ui::shell

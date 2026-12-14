// Bootstrap e2e test (MM-T01 harness substrate proof; suite in MM-T32).
// Drives the app the way the future QA suite will: build the shell
// off-screen, query components by componentID, invoke commands via
// CommandRegistry. The stub panel is registered from src/ui/shell — its
// presence here proves "stub panel appears without touching src/app".
#include "AppHarness.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/app/CommandRegistry.h"
#include "mm/app/PanelSlot.h"
#include "mm/app/ShellModel.h"
#include "mm/ui/shell/StubDemoPanel.h"

namespace
{
    class AppShellBootstrapTest : public juce::UnitTest
    {
    public:
        AppShellBootstrapTest() : juce::UnitTest("app-shell-bootstrap", "mm-e2e") {}

        void runTest() override
        {
            beginTest("shell builds off-screen with slot scaffolding");
            auto shell = mm::app::ShellWindow::create(/*visible=*/false);
            expect(shell != nullptr);
            expect(mm::app::findComponentWithID(*shell, "app-shell-root") != nullptr);

            for (const char* slot : { "app-shell-slot-title-actions",
                                      "app-shell-slot-left-rail",
                                      "app-shell-slot-main-center",
                                      "app-shell-slot-details-side",
                                      "app-shell-slot-bottom-bar" })
                expect(mm::app::findComponentWithID(*shell, slot) != nullptr);

            beginTest("stub panel registered from the UI lane (not src/app) appears by componentID");
            auto* panel = mm::app::findComponentWithID(*shell, "ui-shell-stub-demo");
            expect(panel != nullptr);

            beginTest("CommandRegistry is drivable");
            auto& commands = mm::app::CommandRegistry::instance();
            expect(commands.contains("app-demo-ping"));
            const int before = mm::ui::shell::stubDemoPingCount();
            expect(commands.invoke("app-demo-ping"));
            expect(mm::ui::shell::stubDemoPingCount() == before + 1);
            expect(!commands.invoke("no-such-command"));

            beginTest("demo command is listed");
            bool listed = false;
            for (const auto& cmd : commands.list())
                listed = listed || cmd.id == "app-demo-ping";
            expect(listed);
        }
    };

    // JUCE discovers UnitTests via live instances — declare the instance here
    // (QA suite files in tests/e2e/ follow the same pattern).
    AppShellBootstrapTest appShellBootstrapTestInstance;
} // namespace

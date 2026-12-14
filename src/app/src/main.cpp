// mm-app — standalone Windows shell entry point (M0: launches empty shell,
// card MM-T01 done-criterion "window launches empty shell"). No audio, no DB
// yet: those land behind their own lanes (T02+).
#include <juce_events/juce_events.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include "mm/app/CommandRegistry.h"
#include "mm/app/ShellModel.h"

int main()
{
    juce::ScopedJuceInitialiser_GUI juceScope;

    (void)mm::app::CommandRegistry::instance().invoke("app-open-default-db");
    auto shell = mm::app::ShellWindow::create(/*visible=*/true);

    // Pump the message loop until the user closes the shell window. The real
    // app lifecycle (menus, player, scan flow) arrives with T11 (UI lane).
    while (!shell->closed)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(25);

    shell.reset();
    return 0;
}

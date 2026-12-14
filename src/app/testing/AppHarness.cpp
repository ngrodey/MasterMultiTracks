#include "AppHarness.h"

#include <cstdio>
#include <juce_events/juce_events.h>

namespace mm::harness
{
    namespace
    {
        class ConsoleUnitTestRunner : public juce::UnitTestRunner
        {
        protected:
            void logMessage(const juce::String& message) override
            {
                std::printf("%s\n", message.toRawUTF8());
                std::fflush(stdout);
            }
        };
    } // namespace

    int runUnitTests(const juce::String& category)
    {
        ConsoleUnitTestRunner runner;
        // JUCE 9: filter via UnitTest::getTestsInCategory + runTests.
        runner.runTests(juce::UnitTest::getTestsInCategory(category));

        int failures = 0;
        for (int i = 0; i < runner.getNumResults(); ++i)
            if (const auto* res = runner.getResult(i))
                failures += res->failures;

        std::fflush(stdout);
        // (JUCE 9 removed MessageManager::callMessagesSynchronously — teardown
        // is deterministic here: the shell unique_ptr dies on this thread.)
        return failures;
    }
} // namespace mm::harness

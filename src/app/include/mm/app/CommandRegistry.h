#pragma once
// CommandRegistry — extension point shipped by MM-T01 (docs/PLAN.md §2
// "Extension points"): feature lanes register commands from their own CMake
// targets via static registrars (see RegisterFeature.h); nobody edits
// src/app after M0. The e2e harness drives the app through this registry
// (docs/PLAN.md R-2: native replacement for Playwright command driving).
#include <functional>
#include <vector>

#include <juce_core/juce_core.h>

namespace mm::app
{
    struct Command
    {
        juce::String id;      // stable id, pattern "<area>-<verb>" e.g. "app-demo-ping"
        juce::String title;   // human label (menus/palette)
        juce::String group;   // UI grouping hint
        std::function<void()> invoke;
    };

    class CommandRegistry
    {
    public:
        static CommandRegistry& instance()
        {
            static CommandRegistry r;
            return r;
        }

        // Registration happens at static-init time (single-threaded before
        // main); invocation is UI-thread only.
        void registerCommand(Command cmd)
        {
            jassert(cmd.id.isNotEmpty());
            for (const auto& h : holders)
                jassert(h.id != cmd.id); // duplicate id = lane collision
            holders.push_back(std::move(cmd));
        }

        [[nodiscard]] bool contains(const juce::String& id) const
        {
            return find(id) != nullptr;
        }

        [[nodiscard]] bool invoke(const juce::String& id) const
        {
            if (const auto* cmd = find(id))
            {
                cmd->invoke();
                return true;
            }
            return false;
        }

        [[nodiscard]] std::vector<Command> list() const
        {
            std::vector<Command> out;
            out.reserve(holders.size());
            for (const auto& h : holders)
                out.push_back(h);
            return out;
        }

    private:
        CommandRegistry() = default;

        [[nodiscard]] const Command* find(const juce::String& id) const
        {
            for (const auto& h : holders)
                if (h.id == id)
                    return &h;
            return nullptr;
        }

        std::vector<Command> holders;
    };
} // namespace mm::app

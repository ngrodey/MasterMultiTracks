#pragma once
// App shell — hosts all 5 PanelSlots, drag-and-drop routing, global keyboard
// shortcuts (Ctrl+/Ctrl-/Ctrl0 zoom, S spot marker, Space play/pause,
// Ctrl+Shift+T album trim), and UI scale factor (REQ-VZ-06).
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <juce_gui_extra/juce_gui_extra.h>

namespace mm::app
{
    [[nodiscard]] juce::Component* findComponentWithID(juce::Component& root,
                                                       const juce::String& componentID);

    // Lightweight drop-handler hook registered by the UI shell lane so src/app
    // never depends directly on mm_ui_shell.
    using FileDropCallback = std::function<void(const std::vector<std::string>&)>;
    void setGlobalFileDropHandler(FileDropCallback cb);

    class ShellWindow : public juce::DocumentWindow,
                        public juce::FileDragAndDropTarget
    {
    public:
        explicit ShellWindow(const juce::String& title = "MasterMultiTracks");

        static std::unique_ptr<ShellWindow> create(bool visible);

        std::atomic<bool> closed{ false };

        void closeButtonPressed() override;
        bool keyPressed(const juce::KeyPress& key) override;

        // FileDragAndDropTarget (AC-AM-001/002/003)
        bool isInterestedInFileDrag(const juce::StringArray& files) override;
        void filesDropped(const juce::StringArray& files, int x, int y) override;

        // App-wide zoom scale factor (0.5 .. 2.0, OQ-20 / AC-VZ-011)
        void setUiScaleFactor(float scale);
        float uiScaleFactor() const noexcept { return uiScale_; }

        // Resizable pane dimensions (in unscaled logical px)
        int leftPaneWidth() const noexcept { return leftPaneW_; }
        int rightPaneWidth() const noexcept { return rightPaneW_; }
        int bottomPaneHeight() const noexcept { return bottomPaneH_; }
        void setLeftPaneWidth(int w);
        void setRightPaneWidth(int w);
        void setBottomPaneHeight(int h);

        // Collapsible left library drawer (Concept B Spatial Producer Flow)
        bool isLeftPaneCollapsed() const noexcept { return leftPaneCollapsed_; }
        void setLeftPaneCollapsed(bool collapsed);
        void toggleLeftPaneCollapsed() { setLeftPaneCollapsed(!leftPaneCollapsed_); }

    private:
        class PanelSplitter;
        void buildSlots();
        void resized() override;

        juce::Component content;
        std::vector<std::unique_ptr<juce::Component>> ownedComponents;
        PanelSplitter* leftSplitter_ = nullptr;
        PanelSplitter* rightSplitter_ = nullptr;
        PanelSplitter* bottomSplitter_ = nullptr;
        bool leftPaneCollapsed_ = false;
        int leftPaneW_ = 272;
        int rightPaneW_ = 384;
        int bottomPaneH_ = 256;
        float uiScale_ = 1.0f;
    };
} // namespace mm::app

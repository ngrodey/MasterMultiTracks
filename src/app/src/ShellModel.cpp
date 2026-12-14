// ShellWindow implementation — full 5-slot studio layout + drag-drop + hotkeys.
#include <algorithm>
#include <array>
#include <memory>

#include "mm/app/ShellModel.h"

#include "mm/app/CommandRegistry.h"
#include "mm/app/PanelSlot.h"

namespace mm::app
{
    namespace
    {
        FileDropCallback& globalDropHandler()
        {
            static FileDropCallback cb;
            return cb;
        }
    } // namespace

    void setGlobalFileDropHandler(FileDropCallback cb)
    {
        globalDropHandler() = std::move(cb);
    }

    juce::Component* findComponentWithID(juce::Component& root, const juce::String& componentID)
    {
        if (root.getComponentID() == componentID)
            return &root;
        for (auto* child : root.getChildren())
            if (auto* found = findComponentWithID(*child, componentID))
                return found;
        return nullptr;
    }

    ShellWindow::ShellWindow(const juce::String& title)
        : juce::DocumentWindow(title,
                               juce::Colour(0xff10131a),
                               juce::DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar(true);
        setResizable(true, false);
        setOpaque(true);
        setWantsKeyboardFocus(true);
        buildSlots();
    }

    std::unique_ptr<ShellWindow> ShellWindow::create(bool visible)
    {
        auto shell = std::make_unique<ShellWindow>();
        shell->setBounds(80, 60, 1440, 900);
        shell->setComponentID("app-shell-root");
        if (visible)
            shell->setVisible(true);
        return shell;
    }

    void ShellWindow::closeButtonPressed()
    {
        closed = true;
        setVisible(false);
    }

    bool ShellWindow::isInterestedInFileDrag(const juce::StringArray& files)
    {
        return !files.isEmpty();
    }

    void ShellWindow::filesDropped(const juce::StringArray& files, int, int)
    {
        std::vector<std::string> paths;
        paths.reserve(static_cast<std::size_t>(files.size()));
        for (const auto& f : files)
            paths.push_back(f.toStdString());
        if (auto& cb = globalDropHandler())
            cb(paths);
    }

    bool ShellWindow::keyPressed(const juce::KeyPress& key)
    {
        auto& reg = CommandRegistry::instance();
        const bool ctrl = key.getModifiers().isCommandDown() || key.getModifiers().isCtrlDown();
        const bool shift = key.getModifiers().isShiftDown();
        const int kc = key.getKeyCode();
        const auto ch = key.getTextCharacter();

        if (ctrl && (ch == '+' || ch == '=' || kc == juce::KeyPress::numberPadAdd))
        {
            (void)reg.invoke("vz-zoom-in");
            return true;
        }
        if (ctrl && (ch == '-' || kc == juce::KeyPress::numberPadSubtract))
        {
            (void)reg.invoke("vz-zoom-out");
            return true;
        }
        if (ctrl && (ch == '0' || kc == juce::KeyPress::numberPad0))
        {
            (void)reg.invoke("vz-zoom-reset");
            return true;
        }
        if (ctrl && shift && (kc == 'T' || kc == 't'))
        {
            (void)reg.invoke("wf-trim-album-toggle");
            return true;
        }
        if (!ctrl && (kc == 'S' || kc == 's'))
        {
            (void)reg.invoke("wf-mark-spot");
            return true;
        }
        if (!ctrl && kc == juce::KeyPress::spaceKey)
        {
            (void)reg.invoke("wf-play-toggle");
            return true;
        }
        return juce::DocumentWindow::keyPressed(key);
    }

    // Draggable studio panel splitter (vertical or horizontal)
    class ShellWindow::PanelSplitter : public juce::Component
    {
    public:
        PanelSplitter(bool isVerticalBar,
                      juce::Component& coordSpace,
                      std::function<int()> getCurrentSize,
                      std::function<void(int)> setSize,
                      int defaultSize,
                      int dragSign)
            : vertical_(isVerticalBar),
              coordSpace_(coordSpace),
              getSize_(std::move(getCurrentSize)),
              setSize_(std::move(setSize)),
              defaultSize_(defaultSize),
              dragSign_(dragSign)
        {
            setMouseCursor(vertical_ ? juce::MouseCursor::LeftRightResizeCursor
                                     : juce::MouseCursor::UpDownResizeCursor);
            setRepaintsOnMouseActivity(true);
        }

        void paint(juce::Graphics& g) override
        {
            const bool active = isMouseOverOrDragging();
            if (!active)
                return;

            const auto accent = getLookAndFeel().findColour(juce::TextButton::buttonOnColourId);
            const auto b = getLocalBounds().toFloat();
            g.setColour(accent.withAlpha(isMouseButtonDown() ? 0.55f : 0.30f));
            if (vertical_)
                g.fillRect(b.getCentreX() - 1.0f, b.getY(), 2.0f, b.getHeight());
            else
                g.fillRect(b.getX(), b.getCentreY() - 1.0f, b.getWidth(), 2.0f);

            // Centered pill grip indicator
            g.setColour(accent.withAlpha(isMouseButtonDown() ? 0.95f : 0.80f));
            if (vertical_)
                g.fillRoundedRectangle(b.getCentreX() - 1.5f, b.getCentreY() - 18.0f, 3.0f, 36.0f, 1.5f);
            else
                g.fillRoundedRectangle(b.getCentreX() - 18.0f, b.getCentreY() - 1.5f, 36.0f, 3.0f, 1.5f);
        }

        void mouseDown(const juce::MouseEvent& e) override
        {
            const auto pt = e.getEventRelativeTo(&coordSpace_).getPosition();
            dragStartCoord_ = vertical_ ? pt.x : pt.y;
            dragStartSize_ = getSize_();
        }

        void mouseDrag(const juce::MouseEvent& e) override
        {
            const auto pt = e.getEventRelativeTo(&coordSpace_).getPosition();
            const int cur = vertical_ ? pt.x : pt.y;
            const int delta = (cur - dragStartCoord_) * dragSign_;
            setSize_(dragStartSize_ + delta);
        }

        void mouseDoubleClick(const juce::MouseEvent&) override
        {
            setSize_(defaultSize_);
        }

    private:
        bool vertical_ = true;
        juce::Component& coordSpace_;
        std::function<int()> getSize_;
        std::function<void(int)> setSize_;
        int defaultSize_ = 260;
        int dragSign_ = 1;
        int dragStartCoord_ = 0;
        int dragStartSize_ = 0;
    };

    void ShellWindow::setUiScaleFactor(float scale)
    {
        uiScale_ = std::clamp(scale, 0.5f, 2.0f);
        content.setTransform(juce::AffineTransform::scale(uiScale_));
        resized();
    }

    void ShellWindow::setLeftPaneWidth(int w)
    {
        leftPaneW_ = std::clamp(w, 160, 560);
        resized();
    }

    void ShellWindow::setRightPaneWidth(int w)
    {
        rightPaneW_ = std::clamp(w, 220, 680);
        resized();
    }

    void ShellWindow::setBottomPaneHeight(int h)
    {
        bottomPaneH_ = std::clamp(h, 44, 520);
        resized();
    }

    void ShellWindow::setLeftPaneCollapsed(bool collapsed)
    {
        if (leftPaneCollapsed_ == collapsed)
            return;
        leftPaneCollapsed_ = collapsed;
        resized();
    }

    void ShellWindow::buildSlots()
    {
        setContentOwned(&content, true);

        const std::array<PanelSlot, 5> slots = {
            PanelSlot::titleActions,
            PanelSlot::leftRail,
            PanelSlot::mainCenter,
            PanelSlot::detailsSide,
            PanelSlot::bottomBar,
        };

        for (const auto slot : slots)
        {
            auto container = std::make_unique<juce::Component>();
            container->setComponentID(juce::String("app-shell-slot-") + panelSlotName(slot));
            auto* containerRaw = container.get();

            const auto panels = PanelSlotRegistry::instance().panelsFor(slot);
            const bool hasRealPanel = panels.size() > 1;
            for (const auto& panel : panels)
            {
                auto built = panel.factory();
                if (built == nullptr)
                    continue;
                built->setComponentID(panel.id);
                auto* builtRaw = built.get();
                ownedComponents.push_back(std::move(built));
                // Keep MM-T01 demo stub mounted for bootstrap test lookup, hidden when real panels exist.
                if (hasRealPanel && panel.id == "ui-shell-stub-demo")
                    containerRaw->addChildComponent(*builtRaw);
                else
                    containerRaw->addAndMakeVisible(*builtRaw);
            }

            ownedComponents.push_back(std::move(container));
            content.addAndMakeVisible(*containerRaw);
        }

        // Mount interactive resizable panel splitters on top of slot boundaries
        auto makeSplitter = [&](const char* cid, bool vertical,
                                std::function<int()> getter,
                                std::function<void(int)> setter,
                                int defSize, int sign) -> PanelSplitter*
        {
            auto sp = std::make_unique<PanelSplitter>(vertical, content, std::move(getter), std::move(setter), defSize, sign);
            sp->setComponentID(cid);
            auto* raw = sp.get();
            ownedComponents.push_back(std::move(sp));
            content.addAndMakeVisible(*raw);
            raw->toFront(false);
            return raw;
        };

        leftSplitter_ = makeSplitter("app-shell-splitter-left", true,
                                     [this] { return leftPaneW_; },
                                     [this](int v) { setLeftPaneWidth(v); },
                                     272, +1);
        rightSplitter_ = makeSplitter("app-shell-splitter-right", true,
                                      [this] { return rightPaneW_; },
                                      [this](int v) { setRightPaneWidth(v); },
                                      392, -1);
        bottomSplitter_ = makeSplitter("app-shell-splitter-bottom", false,
                                       [this] { return bottomPaneH_; },
                                       [this](int v) { setBottomPaneHeight(v); },
                                       236, -1);
    }

    void ShellWindow::resized()
    {
        juce::DocumentWindow::resized();
        const auto rawB = content.getLocalBounds();
        const int w = std::max(320, static_cast<int>(static_cast<float>(rawB.getWidth()) / uiScale_));
        const int h = std::max(240, static_cast<int>(static_cast<float>(rawB.getHeight()) / uiScale_));
        juce::Rectangle<int> area(0, 0, w, h);

        const int topH = std::min(136, std::max(108, h / 3));
        const int maxBotH = std::max(44, h - topH - 140);
        const int botH = std::clamp(bottomPaneH_, 44, maxBotH);

        constexpr int minCenterW = 240;
        const int maxLeftW = std::max(160, w - minCenterW - 220);
        const int leftW = leftPaneCollapsed_ ? 0 : std::clamp(leftPaneW_, 160, maxLeftW);
        const int maxRightW = std::max(220, w - leftW - minCenterW);
        const int rightW = std::clamp(rightPaneW_, 220, maxRightW);

        auto topRect = area.removeFromTop(topH);
        auto botRect = area.removeFromBottom(botH);
        const auto midRect = area;
        auto leftRect = leftW > 0 ? area.removeFromLeft(leftW) : juce::Rectangle<int>{};
        auto rightRect = area.removeFromRight(rightW);
        auto centerRect = area;

        auto layoutSlot = [&](PanelSlot slot, juce::Rectangle<int> r)
        {
            if (auto* c = findComponentWithID(content,
                                              juce::String("app-shell-slot-") + panelSlotName(slot)))
            {
                c->setBounds(r);
                const auto local = c->getLocalBounds();
                std::vector<juce::Component*> vis;
                for (auto* child : c->getChildren())
                    if (child->isVisible())
                        vis.push_back(child);
                if (!vis.empty())
                {
                    const int eachH = local.getHeight() / static_cast<int>(vis.size());
                    auto rem = local;
                    for (std::size_t i = 0; i < vis.size(); ++i)
                    {
                        vis[i]->setBounds(i + 1 == vis.size() ? rem : rem.removeFromTop(eachH));
                    }
                }
            }
        };

        layoutSlot(PanelSlot::titleActions, topRect);
        layoutSlot(PanelSlot::leftRail,     leftRect);
        layoutSlot(PanelSlot::mainCenter,   centerRect);
        layoutSlot(PanelSlot::detailsSide,  rightRect);
        layoutSlot(PanelSlot::bottomBar,    botRect);

        constexpr int kSplitterHit = 6;
        if (leftSplitter_ != nullptr)
        {
            leftSplitter_->setVisible(!leftPaneCollapsed_);
            if (!leftPaneCollapsed_)
            {
                leftSplitter_->setBounds(leftRect.getRight() - kSplitterHit / 2, midRect.getY(),
                                         kSplitterHit, midRect.getHeight());
                leftSplitter_->toFront(false);
            }
        }
        if (rightSplitter_ != nullptr)
        {
            rightSplitter_->setBounds(rightRect.getX() - kSplitterHit / 2, midRect.getY(),
                                      kSplitterHit, midRect.getHeight());
            rightSplitter_->toFront(false);
        }
        if (bottomSplitter_ != nullptr)
        {
            bottomSplitter_->setBounds(0, botRect.getY() - kSplitterHit / 2,
                                       w, kSplitterHit);
            bottomSplitter_->toFront(false);
        }
    }
} // namespace mm::app

#include "CrashReporter.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"

namespace tune::crash
{
namespace
{
    class ReportPanel  : public juce::Component
    {
    public:
        ReportPanel (const Report& r, std::function<void()> closeWindow)
            : report (r), close (std::move (closeWindow))
        {
            text.setMultiLine (true, false);
            text.setReadOnly (true);
            text.setScrollbarsShown (true);
            text.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain));
            text.setText (report.text, false);
            const auto& c = ui::colours();
            text.setColour (juce::TextEditor::backgroundColourId, c.sunken);
            text.setColour (juce::TextEditor::textColourId, c.textPrimary);
            text.setColour (juce::TextEditor::outlineColourId, c.border);
            text.setColour (juce::TextEditor::focusedOutlineColourId, c.border);
            text.applyColourToAllText (c.textPrimary);
            addAndMakeVisible (text);

            copyButton.getProperties().set ("primary", true);
            copyButton.onClick = [this]
            {
                juce::SystemClipboard::copyTextToClipboard (report.text);
                copyButton.setButtonText ("Copied");
            };

            revealButton.onClick = [this] { report.file.revealToUser(); };
            revealButton.setEnabled (report.file.existsAsFile());
            closeButton.onClick = [this] { close(); };

            for (auto* b : { &copyButton, &revealButton, &closeButton })
                addAndMakeVisible (b);

            setSize (640, 480);
        }

        void paint (juce::Graphics& g) override
        {
            const auto& c = ui::colours();
            g.fillAll (c.window);

            auto r = getLocalBounds().reduced (24, 20);
            g.setColour (c.textPrimary);
            g.setFont (ui::fonts::semibold (ui::fonts::title));
            g.drawText ("Tune quit unexpectedly", r.removeFromTop (28), juce::Justification::centredLeft, false);

            g.setColour (c.textSecondary);
            g.setFont (ui::fonts::regular (ui::fonts::body));
            g.drawFittedText ("A crash report was saved. Copy it and send it along so the cause can be found "
                              "and fixed. It describes Tune and your plugins, not your music.",
                              r.removeFromTop (44), juce::Justification::centredLeft, 2);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (24, 20);
            r.removeFromTop (28 + 44 + 8);

            auto buttons = r.removeFromBottom (28);
            closeButton.setBounds (buttons.removeFromRight (90));
            buttons.removeFromRight (8);
            copyButton.setBounds (buttons.removeFromRight (160));
            revealButton.setBounds (buttons.removeFromLeft (150));

            r.removeFromBottom (12);
            text.setBounds (r);
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::escapeKey || key == juce::KeyPress::returnKey)
            {
                close();
                return true;
            }

            return false;
        }

    private:
        Report report;
        std::function<void()> close;
        juce::TextEditor text;
        juce::TextButton copyButton { "Copy Crash Report" },
                        #if JUCE_MAC
                         revealButton { "Show in Finder" },
                        #else
                         revealButton { "Show in Explorer" },
                        #endif
                         closeButton { "Close" };
    };

    class ReportWindow  : public juce::DocumentWindow
    {
    public:
        ReportWindow (const Report& report, std::function<void()> onClosed)
            : juce::DocumentWindow ("Tune", ui::colours().window, juce::DocumentWindow::closeButton),
              onClose (std::move (onClosed))
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new ReportPanel (report, [this] { closeButtonPressed(); }), true);
            setResizable (true, false);
            setResizeLimits (480, 320, 2000, 2000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
            toFront (true);
        }

        void closeButtonPressed() override
        {
            setVisible (false);

            // Deleting the window from inside its own callback isn't safe; do it afterwards.
            juce::MessageManager::callAsync ([this] { auto done = std::move (onClose); delete this; if (done) done(); });
        }

    private:
        std::function<void()> onClose;
    };
}

void showReport (const Report& report, std::function<void()> onClose)
{
    new ReportWindow (report, std::move (onClose)); // deletes itself when closed
}

} // namespace tune::crash

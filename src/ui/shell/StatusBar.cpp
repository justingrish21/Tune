#include "StatusBar.h"
#include "engine/PluginCatalog.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"

namespace tune::ui
{
static const juce::String dot = juce::String::fromUTF8 ("  \xc2\xb7  ");

StatusBar::StatusBar (Session& s, ComputerKeyboard& k) : session (s), keyboard (k)
{
    setOpaque (true);
    update();
    startTimerHz (10);
}

void StatusBar::flash (const juce::String& message)
{
    flashText = message;
    flashUntil = juce::Time::getMillisecondCounter() + 3500;
    repaint();
}

void StatusBar::timerCallback()
{
    update();
}

void StatusBar::update()
{
    auto& p = session.project();
    auto newProject = p.getName();
    const bool newEdited = p.hasUnsavedChanges();

    juce::String newDevice;
    if (auto* device = session.engine().get().getDeviceManager().deviceManager.getCurrentAudioDevice())
    {
        const auto rate = device->getCurrentSampleRate();
        const auto block = device->getCurrentBufferSizeSamples();
        newDevice = device->getName() + dot + juce::String (rate / 1000.0, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".")
                      + " kHz" + dot + juce::String (block) + " samples ("
                      + juce::String (rate > 0 ? 1000.0 * block / rate : 0.0, 1) + " ms)";
    }
    else
    {
        newDevice = "No audio output. Open Audio & MIDI Settings (F10).";
    }

    juce::String newKeyboard;
    if (keyboard.isEnabled())
    {
        auto* channel = p.getSelectedChannel();
        const auto heldNotes = keyboard.describeHeldNotes();

        if (channel == nullptr)
            newKeyboard = "Keyboard: add an instrument to play it";
        else if (heldNotes.isNotEmpty())
            newKeyboard = "Playing " + heldNotes + " on " + channel->getName();
        else
            newKeyboard = "Keyboard plays " + channel->getName() + dot + keyboard.describeRange();
    }
    else
    {
        newKeyboard = "Typing keyboard off";
    }

    auto& catalog = session.engine().getPluginCatalog();
    juce::String newScan = catalog.isScanning()
                             ? "Scanning plugins " + juce::String (juce::roundToInt (catalog.getScanProgress() * 100.0f)) + "%"
                             : juce::String();

    if (flashText.isNotEmpty() && juce::Time::getMillisecondCounter() > flashUntil)
    {
        flashText.clear();
        repaint();
    }

    if (newProject != projectText || newEdited != edited || newDevice != deviceText
         || newKeyboard != keyboardText || newScan != scanText)
    {
        projectText = newProject;
        edited = newEdited;
        deviceText = newDevice;
        keyboardText = newKeyboard;
        scanText = newScan;
        repaint();
    }
}

void StatusBar::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.panel);
    g.setColour (c.separator);
    g.fillRect (0, 0, getWidth(), 1);

    auto r = getLocalBounds().reduced (metrics::m, 0);
    g.setFont (fonts::regular (fonts::caption));

    // Left: project
    {
        auto left = r.removeFromLeft (juce::jmin (360, r.getWidth() / 3));

        if (flashText.isNotEmpty())
        {
            g.setColour (c.textPrimary);
            g.drawText (flashText, left, juce::Justification::centredLeft, true);
        }
        else
        {
            auto dotArea = left.removeFromLeft (10).toFloat().withSizeKeepingCentre (6.0f, 6.0f);
            g.setColour (edited ? c.warning : c.success.withAlpha (0.8f));
            g.fillEllipse (dotArea);
            left.removeFromLeft (4);
            g.setColour (c.textSecondary);
            g.drawText (projectText + (edited ? juce::String (" (edited)") : juce::String()), left,
                        juce::Justification::centredLeft, true);
        }
    }

    // Right: computer keyboard
    {
        const auto font = fonts::regular (fonts::caption);
        const int w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, keyboardText)) + 22;
        keyboardArea = r.removeFromRight (w);
        auto k = keyboardArea;
        const bool hot = isMouseOver() && keyboardArea.contains (getMouseXYRelative());

        if (hot)
        {
            g.setColour (c.controlHover);
            g.fillRoundedRectangle (keyboardArea.toFloat().reduced (0.0f, 3.0f), metrics::radiusSmall);
        }

        icons::draw (g, "keyboard", k.removeFromLeft (18).toFloat().withSizeKeepingCentre (13.0f, 13.0f),
                     keyboard.isEnabled() ? c.accent : c.textTertiary);
        g.setColour (keyboard.isEnabled() ? c.textSecondary : c.textTertiary);
        g.drawText (keyboardText, k, juce::Justification::centredLeft, true);
    }

    // Middle: device or scan progress
    r.reduce (metrics::l, 0);
    g.setColour (c.textTertiary);
    g.drawText (scanText.isNotEmpty() ? scanText : deviceText, r, juce::Justification::centred, true);
}

void StatusBar::mouseMove (const juce::MouseEvent&)
{
    repaint (keyboardArea);
}

void StatusBar::mouseUp (const juce::MouseEvent& e)
{
    if (keyboardArea.contains (e.getPosition()))
    {
        keyboard.setEnabled (! keyboard.isEnabled());
        update();
    }
}

juce::String StatusBar::getTooltip()
{
    if (keyboardArea.contains (getMouseXYRelative()))
        return keyboard.isEnabled()
                 ? "Bottom letter row and top row play notes; - and = change octave. Click or press Ctrl+T to turn off."
                 : "Click or press Ctrl+T to play the selected channel from the computer keyboard.";

    return session.project().getFile().getFullPathName();
}

} // namespace tune::ui

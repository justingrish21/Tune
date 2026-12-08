#include "StatusBar.h"
#include "engine/PluginCatalog.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"
#include "ui/design/PanelChrome.h"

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
    // What's playing.
    juce::String newPlaying;
    const bool song = p.getPlayMode() == Project::PlayMode::song;
    const auto pattern = p.getPatternName (p.getCurrentPattern());

    if (p.isRecording())        newPlaying = "Recording" + dot + (song ? juce::String ("song") : pattern);
    else if (p.isPlaying())     newPlaying = song ? juce::String ("Playing the song") : "Playing " + pattern;
    else                        newPlaying = "Stopped" + dot + (song ? juce::String ("Song mode") : pattern);
    const auto newState = p.isRecording() ? 2 : p.isPlaying() ? 1 : 0;

    juce::String newDevice;
    if (auto* device = session.engine().get().getDeviceManager().deviceManager.getCurrentAudioDevice())
    {
        const auto rate = device->getCurrentSampleRate();
        const auto block = device->getCurrentBufferSizeSamples();
        newDevice = juce::String (rate / 1000.0, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " kHz" + dot
                      + juce::String (block) + " smp" + dot
                      + juce::String (rate > 0 ? 1000.0 * block / rate : 0.0, 1) + " ms";
        deviceName = device->getName();
    }
    else
    {
        newDevice = "No audio output (F10)";
        deviceName = {};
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

    if (newPlaying != playingText || newState != playState || newDevice != deviceText
         || newKeyboard != keyboardText || newScan != scanText)
    {
        playingText = newPlaying;
        playState = newState;
        deviceText = newDevice;
        keyboardText = newKeyboard;
        scanText = newScan;
        repaint();
    }
}

void StatusBar::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.bar);
    g.setColour (c.separator);
    g.fillRect (0, 0, getWidth(), 1);

    auto r = getLocalBounds().reduced (metrics::l, 0);
    const auto font = fonts::regular (fonts::caption);
    g.setFont (font);

    // Right: plugin scan progress, then sample rate, buffer and latency.
    {
        const auto mono = fonts::mono (fonts::caption);
        const int w = juce::roundToInt (fonts::tabularWidth (deviceText, mono)) + 4;
        deviceArea = r.removeFromRight (w);
        g.setColour (c.textSecondary);
        fonts::drawTabular (g, deviceText, mono, deviceArea.toFloat(), juce::Justification::centredRight);

        if (scanText.isNotEmpty())
        {
            r.removeFromRight (metrics::xl);
            g.setFont (font);
            g.setColour (c.textSecondary);
            g.drawText (scanText, r.removeFromRight (juce::jmin (r.getWidth() / 3, 180)), juce::Justification::centredRight, true);
        }
    }

    // Left: a flash message, or what's playing.
    {
        auto left = r.removeFromLeft (juce::jmin (320, r.getWidth() / 2));
        g.setFont (font);

        if (flashText.isNotEmpty())
        {
            g.setColour (c.textPrimary);
            g.drawText (flashText, left, juce::Justification::centredLeft, true);
        }
        else
        {
            auto dotArea = left.removeFromLeft (10).toFloat().withSizeKeepingCentre (6.0f, 6.0f);
            g.setColour (playState == 2 ? c.record : playState == 1 ? c.accent : c.textTertiary);
            g.fillEllipse (dotArea);
            left.removeFromLeft (4);
            g.setColour (playState > 0 ? c.textPrimary : c.textSecondary);
            g.drawText (playingText, left, juce::Justification::centredLeft, true);
        }
    }

    // Then what the computer keyboard plays.
    {
        r.removeFromLeft (metrics::m);
        const int w = juce::jmin (r.getWidth(), juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, keyboardText)) + 44);
        keyboardArea = r.removeFromLeft (w);
        auto k = keyboardArea.reduced (6, 0);
        const bool hot = isMouseOver() && keyboardArea.contains (getMouseXYRelative());

        if (hot)
            chrome::fillPill (g, keyboardArea.toFloat().reduced (0.0f, 4.0f), c.controlHover, juce::Colours::transparentBlack);

        icons::draw (g, "keyboard", k.removeFromLeft (16).toFloat().withSizeKeepingCentre (13.0f, 13.0f),
                     keyboard.isEnabled() ? c.accent : c.textTertiary);
        k.removeFromLeft (4);
        g.setColour (keyboard.isEnabled() ? c.textSecondary : c.textTertiary);
        g.drawText (keyboardText, k, juce::Justification::centredLeft, true);
    }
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

    if (deviceArea.contains (getMouseXYRelative()))
        return deviceName.isNotEmpty() ? deviceName + ": sample rate, buffer size and output latency. Change them in Audio & MIDI Settings (F10)."
                                       : juce::String ("No audio output. Open Audio & MIDI Settings (F10).");

    return session.project().getFile().getFullPathName();
}

} // namespace tune::ui

#include "VersionsPanel.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/PanelChrome.h"

namespace tune::ui
{
VersionsPanel::VersionsPanel (Session& s) : session (s)
{
    list.setRowHeight (44);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setOutlineThickness (0);
    addAndMakeVisible (list);

    noteEditor.setTextToShowWhenEmpty ("Note (optional)", colours().textTertiary);
    noteEditor.setFont (fonts::regular (fonts::body));
    noteEditor.onReturnKey = [this] { saveButton.triggerClick(); };
    addAndMakeVisible (noteEditor);

    saveButton.onClick = [this]
    {
        const auto note = noteEditor.getText().trim();

        if (session.getVersions().snapshot (note.isNotEmpty() ? note : juce::String ("Saved by hand")))
            noteEditor.clear();
        else
            session.showError ("Couldn't save a version", "Writing to " + session.getVersions().getFolder().getFullPathName() + " failed.");
    };

    compareButton.setTooltip ("Hear this version against your current work (A/B)");
    compareButton.onClick = [this]
    {
        if (auto* v = selectedVersion())
        {
            comparedTime = v->time;
            session.beginCompare (juce::File (v->file));
        }
    };

    restoreButton.setTooltip ("Go back to this version (your current work is kept as a version first)");
    restoreButton.onClick = [this]
    {
        if (auto* v = selectedVersion())
            session.restoreVersion (juce::File (v->file));   // a copy: the snapshot taken first refreshes this list
    };

    abSwitch.onSelect = [this] (int index) { session.showCompared (index == 1); };
    keepAButton.onClick = [this] { session.endCompare (false); };
    keepBButton.onClick = [this] { session.endCompare (true); };

    for (auto* c : std::initializer_list<juce::Component*> { &saveButton, &compareButton, &restoreButton })
        addAndMakeVisible (c);

    for (auto* c : std::initializer_list<juce::Component*> { &abSwitch, &keepAButton, &keepBButton })
        addChildComponent (c);

    session.getVersions().onChanged = [this] { refresh(); };
    session.addListener (this);
    refresh();
    startTimer (30 * 1000);
    setSize (420, 520);
}

VersionsPanel::~VersionsPanel()
{
    session.getVersions().onChanged = nullptr;
    session.removeListener (this);
}

void VersionsPanel::refresh()
{
    const auto selectedFile = selectedVersion() != nullptr ? selectedVersion()->file : juce::File();
    versions = session.getVersions().getVersions();
    list.updateContent();

    for (int i = 0; i < versions.size(); ++i)
        if (versions.getReference (i).file == selectedFile)
            list.selectRow (i, true, true);

    const bool comparing = session.isComparing();
    abSwitch.setVisible (comparing);
    keepAButton.setVisible (comparing);
    keepBButton.setVisible (comparing);
    abSwitch.setSelected (session.isShowingB() ? 1 : 0, false);

    updateButtons();
    resized();
    repaint();
}

void VersionsPanel::updateButtons()
{
    const bool chosen = selectedVersion() != nullptr;
    compareButton.setEnabled (chosen);
    restoreButton.setEnabled (chosen);
}

const Versions::Version* VersionsPanel::selectedVersion() const
{
    const auto row = list.getSelectedRow();
    return juce::isPositiveAndBelow (row, versions.size()) ? &versions.getReference (row) : nullptr;
}

juce::String VersionsPanel::describeTime (juce::Time t)
{
    const auto now = juce::Time::getCurrentTime();
    const auto minutes = (int) (now - t).inMinutes();

    if (minutes < 1)        return "Just now";
    if (minutes < 60)       return juce::String (minutes) + " min ago";
    if (minutes < 24 * 60)  return juce::String (minutes / 60) + (minutes / 60 == 1 ? " hour ago" : " hours ago");

    const auto days = minutes / (24 * 60);
    return juce::String (days) + (days == 1 ? " day ago" : " days ago");
}

void VersionsPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, versions.size()))
        return;

    const auto& c = colours();
    const auto& v = versions.getReference (row);
    auto r = juce::Rectangle<int> (width, height).reduced (2, 2);

    if (selected)
    {
        g.setColour (c.accentSubtle);
        g.fillRoundedRectangle (r.toFloat(), (float) metrics::wellRadius);
    }

    r.reduce (metrics::m, 4);
    auto top = r.removeFromTop (r.getHeight() / 2);

    // The clock time in mono; the date when it isn't today.
    const auto today = juce::Time::getCurrentTime().formatted ("%Y-%m-%d") == v.time.formatted ("%Y-%m-%d");
    g.setColour (c.textPrimary);
    g.setFont (fonts::monoMedium (fonts::body));
    g.drawText (v.time.formatted (today ? "%H:%M" : "%d %b %H:%M"), top.removeFromLeft (110), juce::Justification::centredLeft, false);

    g.setColour (c.textSecondary);
    g.setFont (fonts::regular (fonts::caption));
    g.drawText (describeTime (v.time), top, juce::Justification::centredRight, false);

    g.setColour (v.note == "Auto" ? c.textSecondary : c.textPrimary);
    g.setFont (fonts::regular (fonts::body));
    g.drawText (v.note == "Auto" ? juce::String ("Automatic") : v.note, r, juce::Justification::centredLeft, true);
}

void VersionsPanel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    list.selectRow (row);
    compareButton.triggerClick();
}

void VersionsPanel::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.panel);

    auto header = titleArea;
    g.setColour (c.textPrimary);
    g.setFont (fonts::semibold (fonts::title));
    g.drawText ("Versions", header.removeFromTop (24), juce::Justification::centredLeft, false);

    g.setColour (c.textSecondary);
    g.setFont (fonts::regular (fonts::caption));
    g.drawFittedText (session.project().getName() + juce::String::fromUTF8 ("  \xc2\xb7  ") + juce::String (versions.size())
                    + (versions.size() == 1 ? " version" : " versions") + " (the last " + juce::String (Versions::maxVersions)
                    + " are kept; one every " + juce::String (Versions::autoSnapshotMinutes) + " minutes while you work, and on every save)",
                header, juce::Justification::topLeft, 2, 1.0f);

    if (session.isComparing())
    {
        chrome::fillWell (g, bannerArea.toFloat());
        g.setColour (c.textPrimary);
        g.setFont (fonts::regular (fonts::body));
        g.drawFittedText ("Comparing your work (A) with the version from " + comparedTime.formatted ("%H:%M")
                        + " (B). Changes made while comparing aren't kept.",
                    bannerArea.reduced (metrics::m, 0).removeFromTop (40), juce::Justification::centredLeft, 2, 1.0f);
    }

    if (versions.isEmpty())
    {
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawFittedText ("No versions yet. One is kept every few minutes while you work and each time you save.",
                          list.getBounds().reduced (metrics::xl), juce::Justification::centred, 3);
    }
}

void VersionsPanel::resized()
{
    auto r = getLocalBounds().reduced (metrics::l);
    titleArea = r.removeFromTop (60);

    bannerArea = {};

    if (session.isComparing())
    {
        bannerArea = r.removeFromTop (88);
        auto row = bannerArea.reduced (metrics::m, 0).withTrimmedTop (40).removeFromTop (34).reduced (0, 2);
        abSwitch.setBounds (row.removeFromLeft (abSwitch.getIdealWidth (row.getHeight())));
        keepBButton.setBounds (row.removeFromRight (104));
        row.removeFromRight (metrics::s);
        keepAButton.setBounds (row.removeFromRight (104));
        r.removeFromTop (metrics::m);
    }

    auto footer = r.removeFromBottom (32);
    saveButton.setBounds (footer.removeFromRight (110));
    footer.removeFromRight (metrics::s);
    noteEditor.setBounds (footer);
    r.removeFromBottom (metrics::m);

    auto actions = r.removeFromBottom (32);
    restoreButton.setBounds (actions.removeFromRight (90));
    actions.removeFromRight (metrics::s);
    compareButton.setBounds (actions.removeFromRight (90));
    r.removeFromBottom (metrics::s);

    list.setBounds (r);
}

} // namespace tune::ui

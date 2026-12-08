#include "PatternSelector.h"
#include "app/CommandIDs.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"

namespace tune::ui
{
PatternSelector::PatternSelector (Session& s, juce::ApplicationCommandManager& cm)
    : session (s), commands (cm)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip ("Pattern: click for patterns, scroll to switch (Alt+Up / Alt+Down)");
    session.addListener (this);
    session.project().addListener (this);
}

PatternSelector::~PatternSelector()
{
    session.project().removeListener (this);
    session.removeListener (this);
}

void PatternSelector::sessionProjectAboutToChange()
{
    finishRenaming (false);
    session.project().removeListener (this);
}

void PatternSelector::sessionProjectChanged()
{
    session.project().removeListener (this); // saveAs also reports a change without a swap
    session.project().addListener (this);
    repaint();
}

juce::PopupMenu PatternSelector::makeColourMenu (Project& p)
{
    juce::PopupMenu menu;
    const auto id = p.getCurrentPattern();

    for (auto col : Project::getChannelPalette())
    {
        juce::PopupMenu::Item item;
        item.text = "     ";
        item.isTicked = p.getPatternColour (id) == col;
        item.action = [proj = juce::WeakReference<Project> (&p), id, col]
        {
            if (proj != nullptr) // the Mac menu bar runs this later; the project may be gone
            {
                proj->beginUndoStep();
                proj->setPatternColour (id, col);
            }
        };

        auto swatch = std::make_unique<juce::DrawablePath>();
        juce::Path path;
        path.addRoundedRectangle (0.0f, 0.0f, 14.0f, 14.0f, 3.0f);
        swatch->setPath (path);
        swatch->setFill (col);
        item.image = std::move (swatch);
        menu.addItem (std::move (item));
    }

    return menu;
}

void PatternSelector::showMenu()
{
    auto& p = session.project();
    juce::PopupMenu m;
    const auto current = p.getCurrentPattern();

    for (auto id : p.getPatternIds())
    {
        juce::PopupMenu::Item item (p.getPatternName (id));
        item.isTicked = id == current;
        item.action = [this, id] { session.project().setCurrentPattern (id); };

        auto dot = std::make_unique<juce::DrawablePath>();
        juce::Path path;
        path.addEllipse (0.0f, 0.0f, 10.0f, 10.0f);
        dot->setPath (path);
        dot->setFill (p.getPatternColour (id));
        item.image = std::move (dot);
        m.addItem (std::move (item));
    }

    m.addSeparator();
    m.addCommandItem (&commands, commands::newPattern);
    m.addCommandItem (&commands, commands::clonePattern);
    m.addCommandItem (&commands, commands::renamePattern);
    m.addSubMenu ("Colour", makeColourMenu (p));
    m.addSeparator();
    m.addCommandItem (&commands, commands::deletePattern);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

void PatternSelector::startRenaming()
{
    if (editor != nullptr)
        return;

    editor = std::make_unique<juce::TextEditor>();
    editor->setFont (fonts::medium (fonts::body));
    editor->setText (session.project().getPatternName (session.project().getCurrentPattern()), false);
    editor->setIndents (6, 0);
    editor->setJustification (juce::Justification::centredLeft);
    editor->onReturnKey = [this] { finishRenaming (true); };
    editor->onEscapeKey = [this] { finishRenaming (false); };
    editor->onFocusLost = [this] { finishRenaming (true); };
    addAndMakeVisible (*editor);
    resized();
    editor->selectAll();
    editor->grabKeyboardFocus();
}

void PatternSelector::finishRenaming (bool apply)
{
    if (editor == nullptr)
        return;

    // Take it out first: the focus change below would call this again.
    auto old = std::move (editor);
    auto& p = session.project();

    if (apply)
    {
        const auto id = p.getCurrentPattern();
        const auto name = old->getText().trim();

        if (name.isNotEmpty() && name != p.getPatternName (id))
        {
            p.beginUndoStep();
            p.renamePattern (id, name);
        }
    }

    // This may be running inside one of the editor's own callbacks, so delete it later.
    removeChildComponent (old.get());
    juce::MessageManager::callAsync ([doomed = std::shared_ptr<juce::TextEditor> (std::move (old))] {});

    // Give the keyboard back to the window, so shortcuts and the typing keyboard work (and
    // keys don't land in the next text field).
    if (auto* window = findParentComponentOfClass<juce::ResizableWindow>())
        if (auto* content = window->getContentComponent())
            content->grabKeyboardFocus();

    repaint();
}

void PatternSelector::mouseDown (const juce::MouseEvent&)
{
    if (editor == nullptr)
        showMenu();
}

void PatternSelector::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    wheelAccumulator += wheel.deltaY * (wheel.isReversed ? -1.0f : 1.0f);

    if (std::abs (wheelAccumulator) >= 0.12f)
    {
        session.project().selectAdjacentPattern (wheelAccumulator > 0.0f ? -1 : 1);
        wheelAccumulator = 0.0f;
    }
}

void PatternSelector::paint (juce::Graphics& g)
{
    const auto& c = colours();
    auto& p = session.project();
    const auto id = p.getCurrentPattern();
    auto r = getLocalBounds().toFloat();

    g.setColour (isMouseOver (true) ? c.controlHover : c.control);
    g.fillRoundedRectangle (r, metrics::radius);

    if (editor != nullptr)
        return;

    auto inner = r.reduced (8.0f, 0.0f);
    const auto dot = inner.removeFromLeft (10.0f).withSizeKeepingCentre (10.0f, 10.0f);
    g.setColour (p.getPatternColour (id));
    g.fillEllipse (dot);
    inner.removeFromLeft (7.0f);

    icons::draw (g, "chevron-down", inner.removeFromRight (14.0f).withSizeKeepingCentre (12.0f, 12.0f), c.textSecondary);
    inner.removeFromRight (4.0f);

    g.setColour (c.textPrimary);
    g.setFont (fonts::medium (fonts::body));
    g.drawText (p.getPatternName (id), inner, juce::Justification::centredLeft, true);
}

void PatternSelector::resized()
{
    if (editor != nullptr)
        editor->setBounds (getLocalBounds().reduced (2));
}

} // namespace tune::ui

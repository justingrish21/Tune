#include "EffectEditor.h"
#include "engine/BuiltInEffects.h"
#include "engine/LimiterPlugin.h"
#include "engine/StereoDelayPlugin.h"
#include "engine/Project.h"
#include "ui/controls/Knob.h"
#include "ui/design/Theme.h"
#include "ui/controls/ParameterMenu.h"
#include "ui/design/Fonts.h"

namespace tune::ui
{
namespace
{
    constexpr int pad = 16, headerHeight = 56, groupTitleHeight = 20, knobSize = 44, knobCell = 64, labelHeight = 32;

    /// How a knob's 0..1 maps to a value (and back).
    struct Mapping
    {
        std::function<float (float)> to0to1, from0to1;
    };

    //==============================================================================
    // Frequency graphs: 20 Hz - 20 kHz on a log scale.
    constexpr float minHz = 20.0f, maxHz = 20000.0f;

    float xForHz (float hz, juce::Rectangle<float> r)
    {
        return r.getX() + r.getWidth() * std::log (hz / minHz) / std::log (maxHz / minHz);
    }

    float hzForX (float x, juce::Rectangle<float> r)
    {
        return minHz * std::pow (maxHz / minHz, juce::jlimit (0.0f, 1.0f, (x - r.getX()) / r.getWidth()));
    }

    float yForDb (float db, float range, juce::Rectangle<float> r)
    {
        return juce::jmap (db, range, -range, r.getY(), r.getBottom());
    }

    void drawFrequencyGrid (juce::Graphics& g, juce::Rectangle<float> r, float dbRange)
    {
        const auto& c = colours();
        g.setFont (fonts::regular (fonts::caption));

        for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            const auto x = xForHz (hz, r);
            g.setColour (c.separator);
            g.drawVerticalLine (juce::roundToInt (x), r.getY(), r.getBottom());

            g.setColour (c.textSecondary);
            g.drawText (hz >= 1000.0f ? juce::String (juce::roundToInt (hz / 1000.0f)) + "k" : juce::String (juce::roundToInt (hz)),
                        juce::Rectangle<float> (x + 3.0f, r.getBottom() - 16.0f, 40.0f, 14.0f), juce::Justification::left, false);
        }

        for (float db : { -dbRange / 2.0f, 0.0f, dbRange / 2.0f })
        {
            const auto y = yForDb (db, dbRange, r);
            g.setColour (db == 0.0f ? c.border : c.separator);
            g.drawHorizontalLine (juce::roundToInt (y), r.getX(), r.getRight());
        }
    }

    void strokeCurve (juce::Graphics& g, const juce::Path& curve, juce::Rectangle<float> r, float zeroY)
    {
        const auto& c = colours();
        juce::Path fill (curve);
        fill.lineTo (r.getRight(), zeroY);
        fill.lineTo (r.getX(), zeroY);
        fill.closeSubPath();
        g.setColour (c.accent.withAlpha (0.14f));
        g.fillPath (fill);

        g.setColour (c.accent);
        g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    //==============================================================================
    /** The common frame: header, an optional graph, groups of labelled knobs, toggles. */
    class Editor  : public te::Plugin::EditorComponent,
                    private juce::Timer
    {
    public:
        explicit Editor (te::Plugin& p) : plugin (p)
        {
            setOpaque (true);
            startTimerHz (10);
        }

        bool allowWindowResizing() override                                 { return false; }
        juce::ComponentBoundsConstrainer* getBoundsConstrainer() override   { return nullptr; }

        void paint (juce::Graphics& g) override
        {
            const auto& c = colours();
            g.fillAll (c.panel);

            auto header = getLocalBounds().reduced (pad, 0).removeFromTop (headerHeight);
            g.setColour (c.textPrimary);
            g.setFont (fonts::semibold (fonts::title));
            g.drawText (builtin::nameOf (plugin), header.removeFromTop (headerHeight / 2 + 6).withTrimmedTop (8),
                        juce::Justification::bottomLeft, true);
            g.setColour (c.textSecondary);
            g.setFont (fonts::regular (fonts::caption));
            g.drawText (subtitle(), header, juce::Justification::topLeft, true);

            if (graph != nullptr)
            {
                g.setColour (c.sunken);
                g.fillRoundedRectangle (graph->getBounds().toFloat().expanded (1.0f), metrics::radius);
            }

            for (auto& group : groups)
            {
                g.setColour (c.surface);
                g.fillRoundedRectangle (group.area.toFloat(), metrics::radiusLarge);

                g.setColour (c.textSecondary);
                g.setFont (fonts::semibold (fonts::caption));
                g.drawText (group.title.toUpperCase(), group.area.reduced (metrics::m, 0).removeFromTop (groupTitleHeight + 6),
                            juce::Justification::bottomLeft, false);
            }

            for (auto& control : controls)
            {
                auto r = control->knob.getBounds().withSizeKeepingCentre (knobCell, knobSize)
                                                  .translated (0, knobSize).withHeight (labelHeight);
                g.setColour (c.textSecondary);
                g.setFont (fonts::medium (fonts::caption));
                g.drawText (control->label, r.removeFromTop (14), juce::Justification::centred, false);
                g.setColour (c.textSecondary);
                g.setFont (fonts::regular (fonts::caption));
                g.drawText (control->shownValue, r.removeFromTop (14), juce::Justification::centred, false);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (pad, 0);
            auto header = r.removeFromTop (headerHeight);

            // Toggles on the right of the header.
            auto toggleArea = header.withSizeKeepingCentre (header.getWidth(), 28);
            for (int i = toggles.size(); --i >= 0;)
            {
                auto* t = toggles[i];
                t->setBounds (toggleArea.removeFromRight (t->getBestWidthForHeight (28) + 24));
                toggleArea.removeFromRight (metrics::s);
            }

            if (graph != nullptr)
            {
                graph->setBounds (r.removeFromTop (graphHeight));
                r.removeFromTop (metrics::m);
            }

            auto row = r.removeFromTop (groupTitleHeight + 8 + knobSize + labelHeight + metrics::m);
            for (auto& group : groups)
            {
                group.area = row.removeFromLeft (group.width());
                row.removeFromLeft (metrics::m);

                auto cells = group.area.reduced (metrics::s, 0).withTrimmedTop (groupTitleHeight + 8);
                for (auto* control : group.controls)
                    control->knob.setBounds (cells.removeFromLeft (knobCell).removeFromTop (knobSize)
                                                  .withSizeKeepingCentre (knobSize, knobSize));
            }

            for (auto& extra : extraWidgets)
                extra.second (*extra.first);
        }

    protected:
        struct Control
        {
            Knob knob;
            juce::String label, shownValue;
            std::function<juce::String()> valueText;
        };

        struct Group
        {
            juce::String title;
            std::vector<Control*> controls;
            juce::Rectangle<int> area;
            int extraWidth = 0;   // room after the knobs for other widgets (the sidechain source)

            int width() const   { return (int) controls.size() * knobCell + extraWidth + 2 * metrics::s; }
        };

        te::Plugin& plugin;
        std::vector<std::unique_ptr<Control>> controls;
        std::vector<Group> groups;
        std::unique_ptr<juce::Component> graph;
        int graphHeight = 170;
        juce::OwnedArray<juce::TextButton> toggles;
        std::vector<std::pair<juce::Component*, std::function<void (juce::Component&)>>> extraWidgets;

        virtual juce::String subtitle()     { return "Tune"; }
        /// A number that changes whenever the graph would look different (checked 10 times a second).
        virtual double graphState()         { return 0.0; }

        void beginUndoStep()                { plugin.edit.getUndoManager().beginNewTransaction(); }

        void beginGroup (const juce::String& title)
        {
            groups.push_back ({ title, {}, {}, 0 });
        }

        Control& addKnob (te::AutomatableParameter::Ptr param, const juce::String& label, bool bipolar = false,
                          std::optional<Mapping> mapping = {})
        {
            auto* p = param.get();
            const auto range = p->valueRange;   // with its skew, so times and frequencies feel right
            Mapping m = mapping.value_or (Mapping { [range] (float v) { return range.convertTo0to1 (v); },
                                                    [range] (float v) { return range.convertFrom0to1 (v); } });

            auto& control = addControl (label,
                                        [p, m] { return m.to0to1 (p->getCurrentValue()); },
                                        [p, m] (float v) { p->setParameter (m.from0to1 (v), juce::sendNotification); },
                                        [p, m] (float v) { return p->valueToString (m.from0to1 (v)); },
                                        m.to0to1 (p->getDefaultValue().value_or (p->getCurrentValue())));
            control.knob.bipolar = bipolar;
            control.knob.onPopupMenu = [knob = &control.knob, param] { showParameterMenu (*knob, *param); };
            control.knob.setTooltip (p->getParameterName());
            return control;
        }

        Control& addControl (const juce::String& label, std::function<float()> get, std::function<void (float)> set,
                             std::function<juce::String (float)> format, float defaultValue)
        {
            auto c = std::make_unique<Control>();
            c->label = label;
            c->knob.getValue = get;
            c->knob.setValue = set;
            c->knob.format = format;
            c->knob.defaultValue = defaultValue;
            c->knob.onEditStart = [this] { beginUndoStep(); };
            c->valueText = [get, format] { return format (get()); };
            c->shownValue = c->valueText();
            c->knob.refresh();
            addAndMakeVisible (c->knob);

            jassert (! groups.empty());
            groups.back().controls.push_back (c.get());
            controls.push_back (std::move (c));
            return *controls.back();
        }

        juce::TextButton& addToggle (const juce::String& text, const juce::String& tooltip,
                                     std::function<bool()> get, std::function<void (bool)> set)
        {
            auto* b = toggles.add (new juce::TextButton (text));
            b->setClickingTogglesState (true);
            b->setTooltip (tooltip);
            b->setToggleState (get(), juce::dontSendNotification);
            b->onClick = [this, b, set] { beginUndoStep(); set (b->getToggleState()); };
            toggleGetters.push_back ({ b, get });
            addAndMakeVisible (b);
            return *b;
        }

        /// Sets the window's size from its contents (call at the end of the constructor).
        void finishLayout()
        {
            int width = 0;
            for (auto& group : groups)
                width += group.width() + metrics::m;

            width = juce::jmax (minWidth, width - metrics::m) + 2 * pad;
            const int height = headerHeight + (graph != nullptr ? graphHeight + metrics::m : 0)
                             + groupTitleHeight + 8 + knobSize + labelHeight + metrics::m + pad;
            setSize (width, height);
        }

        int minWidth = 360;

    private:
        std::vector<std::pair<juce::Button*, std::function<bool()>>> toggleGetters;
        double lastGraphState = 0.0;

        void timerCallback() override
        {
            // Follow changes made elsewhere: undo, automation, the inspector.
            for (auto& control : controls)
            {
                control->knob.refresh();
                auto text = control->valueText();

                if (text != control->shownValue)
                {
                    control->shownValue = text;
                    repaint (control->knob.getBounds().withSizeKeepingCentre (knobCell, knobSize)
                                                      .translated (0, knobSize).withHeight (labelHeight));
                }
            }

            for (auto& [button, get] : toggleGetters)
                button->setToggleState (get(), juce::dontSendNotification);

            if (graph != nullptr)
                if (const auto state = graphState(); state != lastGraphState)
                {
                    lastGraphState = state;
                    graph->repaint();
                }
        }
    };

    /// A graph drawn by a function, optionally answering the mouse.
    struct Graph  : public juce::Component,
                    public juce::SettableTooltipClient
    {
        std::function<void (juce::Graphics&, juce::Rectangle<float>)> draw;
        std::function<void (const juce::MouseEvent&)> onDown, onDrag, onUp;
        std::function<void (const juce::MouseEvent&, const juce::MouseWheelDetails&)> onWheel;
        std::function<void (const juce::MouseEvent&)> onMove;

        void paint (juce::Graphics& g) override     { if (draw) draw (g, getLocalBounds().toFloat().reduced (1.0f)); }
        void mouseDown (const juce::MouseEvent& e) override  { if (onDown) onDown (e); }
        void mouseDrag (const juce::MouseEvent& e) override  { if (onDrag) onDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override    { if (onUp) onUp (e); }
        void mouseMove (const juce::MouseEvent& e) override  { if (onMove) onMove (e); }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (onWheel) onWheel (e, w);
            else Component::mouseWheelMove (e, w);
        }
    };

    //==============================================================================
    class EqEditor  : public Editor
    {
    public:
        explicit EqEditor (te::EqualiserPlugin& p) : Editor (p), eq (p)
        {
            bands = { { { p.loFreq, p.loGain, p.loQ }, { p.midFreq1, p.midGain1, p.midQ1 },
                        { p.midFreq2, p.midGain2, p.midQ2 }, { p.hiFreq, p.hiGain, p.hiQ } } };
            const char* titles[] = { "Low Shelf", "Mid", "Mid", "High Shelf" };

            for (size_t i = 0; i < bands.size(); ++i)
            {
                beginGroup (titles[i]);
                addKnob (bands[i].freq, "Freq", false, logMapping (bands[i].freq));
                addKnob (bands[i].gain, "Gain", true);
                addKnob (bands[i].q, "Q");
            }

            auto* g = new Graph();
            g->draw = [this] (juce::Graphics& gr, juce::Rectangle<float> r) { drawCurve (gr, r); };
            g->onDown = [this, g] (const juce::MouseEvent& e) { dragged = bandAt (e.position, g->getLocalBounds().toFloat()); if (dragged >= 0) beginUndoStep(); };
            g->onDrag = [this, g] (const juce::MouseEvent& e) { if (dragged >= 0) moveBand ((size_t) dragged, e.position, g->getLocalBounds().toFloat()); };
            g->onUp = [this] (const juce::MouseEvent&) { dragged = -1; };
            g->onMove = [g, this] (const juce::MouseEvent& e)
            {
                g->setMouseCursor (bandAt (e.position, g->getLocalBounds().toFloat()) >= 0 ? juce::MouseCursor::DraggingHandCursor
                                                                                             : juce::MouseCursor::NormalCursor);
            };
            g->onWheel = [this, g] (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
            {
                // Scrolling over a band's dot changes its width (Q).
                if (auto b = bandAt (e.position, g->getLocalBounds().toFloat()); b >= 0)
                {
                    auto& q = *bands[(size_t) b].q;
                    beginUndoStep();
                    q.setParameter (q.valueRange.snapToLegalValue (q.getCurrentValue() * (w.deltaY > 0 ? 1.15f : 1.0f / 1.15f)),
                                    juce::sendNotification);
                }
            };
            g->setTooltip ("Drag a band's dot to change its frequency and gain; scroll over it to change its width");
            graph.reset (g);
            addAndMakeVisible (*graph);
            finishLayout();
        }

    private:
        struct Band { te::AutomatableParameter::Ptr freq, gain, q; };
        te::EqualiserPlugin& eq;
        std::array<Band, 4> bands;
        int dragged = -1;
        static constexpr float dbRange = 24.0f;

        static Mapping logMapping (te::AutomatableParameter::Ptr p)
        {
            const auto lo = p->valueRange.start, hi = p->valueRange.end;
            return { [lo, hi] (float v) { return std::log (v / lo) / std::log (hi / lo); },
                     [lo, hi] (float t) { return lo * std::pow (hi / lo, t); } };
        }

        double graphState() override
        {
            double s = 0.0;
            for (auto& b : bands)
                s = s * 31.0 + b.freq->getCurrentValue() + b.gain->getCurrentValue() * 7.0 + b.q->getCurrentValue() * 13.0;
            return s;
        }

        juce::String subtitle() override    { return juce::String::fromUTF8 ("Tune  \xc2\xb7  four bands"); }

        juce::Point<float> dotFor (const Band& b, juce::Rectangle<float> r) const
        {
            return { xForHz (b.freq->getCurrentValue(), r), yForDb (b.gain->getCurrentValue(), dbRange, r) };
        }

        int bandAt (juce::Point<float> pos, juce::Rectangle<float> r) const
        {
            int best = -1;
            float bestDistance = 14.0f;

            for (size_t i = 0; i < bands.size(); ++i)
                if (auto d = dotFor (bands[i], r).getDistanceFrom (pos); d < bestDistance)
                {
                    best = (int) i;
                    bestDistance = d;
                }

            return best;
        }

        void moveBand (size_t i, juce::Point<float> pos, juce::Rectangle<float> r)
        {
            auto& b = bands[i];
            b.freq->setParameter (b.freq->valueRange.snapToLegalValue (hzForX (pos.x, r)), juce::sendNotification);
            b.gain->setParameter (b.gain->valueRange.snapToLegalValue (juce::jmap (pos.y, r.getY(), r.getBottom(), dbRange, -dbRange)),
                                  juce::sendNotification);
        }

        void drawCurve (juce::Graphics& g, juce::Rectangle<float> r)
        {
            drawFrequencyGrid (g, r, dbRange);

            juce::Path curve;
            for (float x = r.getX(); x <= r.getRight(); x += 2.0f)
            {
                const auto y = yForDb (juce::jlimit (-dbRange, dbRange, eq.getDBGainAtFrequency (hzForX (x, r))), dbRange, r);
                if (x == r.getX()) curve.startNewSubPath (x, y);
                else               curve.lineTo (x, y);
            }

            strokeCurve (g, curve, r, yForDb (0.0f, dbRange, r));

            const auto& c = colours();
            for (size_t i = 0; i < bands.size(); ++i)
            {
                const auto dot = dotFor (bands[i], r);
                g.setColour (c.panel);
                g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (dot));
                g.setColour (c.accent);
                g.drawEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (dot), 2.0f);
                g.setColour (c.textPrimary);
                g.setFont (fonts::semibold (9.0f));
                g.drawText (juce::String ((int) i + 1), juce::Rectangle<float> (12.0f, 12.0f).withCentre (dot), juce::Justification::centred, false);
            }
        }
    };

    //==============================================================================
    class CompressorEditor  : public Editor
    {
    public:
        explicit CompressorEditor (te::CompressorPlugin& p) : Editor (p), comp (p)
        {
            beginGroup ("Dynamics");
            // Threshold is stored as a gain; turn it in dB.
            auto* threshold = &p.thresholdGain.getParameter();
            addControl ("Threshold",
                        [threshold] { return juce::jmap (juce::Decibels::gainToDecibels (threshold->getCurrentValue()), -40.0f, 0.0f, 0.0f, 1.0f); },
                        [threshold] (float v) { threshold->setParameter (juce::Decibels::decibelsToGain (juce::jmap (v, -40.0f, 0.0f)), juce::sendNotification); },
                        [] (float v) { return juce::String (juce::jmap (v, -40.0f, 0.0f), 1) + " dB"; },
                        juce::jmap (-6.0f, -40.0f, 0.0f, 0.0f, 1.0f)).knob.setTooltip ("Threshold");

            // Ratio is stored as its inverse (0 = infinite): turn right for more compression.
            auto* ratio = &p.ratio.getParameter();
            addControl ("Ratio",
                        [ratio] { return 1.0f - ratio->getCurrentValue() / 0.95f; },
                        [ratio] (float v) { ratio->setParameter ((1.0f - v) * 0.95f, juce::sendNotification); },
                        [ratio] (float v) { return ratio->valueToString ((1.0f - v) * 0.95f); },
                        1.0f - 0.5f / 0.95f).knob.setTooltip ("Ratio");

            addKnob (&p.attackMs.getParameter(), "Attack");
            addKnob (&p.releaseMs.getParameter(), "Release");
            addKnob (&p.outputDb.getParameter(), "Output");

            beginGroup ("Sidechain");
            addKnob (&p.sidechainDb.getParameter(), "Gain");
            groups.back().extraWidth = 150;

            sourceButton.onClick = [this] { showSourceMenu(); };
            sourceButton.setTooltip ("Let another channel or insert drive the compressor (ducking)");
            addAndMakeVisible (sourceButton);
            extraWidgets.push_back ({ &sourceButton, [this] (juce::Component& b)
            {
                auto area = groups.back().area.reduced (metrics::s, 0).withTrimmedTop (groupTitleHeight + 8);
                area.removeFromLeft (knobCell + metrics::s);
                b.setBounds (area.removeFromTop (28).withTrimmedRight (metrics::s));
            } });
            updateSourceButton();

            auto* g = new Graph();
            g->draw = [this] (juce::Graphics& gr, juce::Rectangle<float> r) { drawTransfer (gr, r); };
            graph.reset (g);
            addAndMakeVisible (*graph);
            graphHeight = 150;
            minWidth = 0;
            finishLayout();
        }

    private:
        te::CompressorPlugin& comp;
        juce::TextButton sourceButton;

        double graphState() override
        {
            updateSourceButton();
            return comp.thresholdGain.getCurrentValue() * 1000.0 + comp.ratio.getCurrentValue() + comp.outputDb.getCurrentValue() * 31.0;
        }

        juce::String subtitle() override
        {
            auto* source = builtin::getSidechainSource (comp);
            return source != nullptr ? juce::String::fromUTF8 ("Tune  \xc2\xb7  ducking under ") + source->getName() : juce::String ("Tune");
        }

        void updateSourceButton()
        {
            auto* source = builtin::getSidechainSource (comp);
            const auto text = source != nullptr ? source->getName() : juce::String ("No Sidechain");

            if (sourceButton.getButtonText() != text)
            {
                sourceButton.setButtonText (text);
                repaint (0, 0, getWidth(), headerHeight);
            }
        }

        void showSourceMenu()
        {
            juce::PopupMenu m;
            auto* current = builtin::getSidechainSource (comp);
            const auto pluginID = comp.itemID;
            auto& edit = comp.edit;

            // Each action finds the plugin and track again: the menu may outlive this window.
            auto choose = [&edit, pluginID] (te::EditItemID trackID)
            {
                return [&edit, pluginID, trackID]
                {
                    if (auto p = te::findPluginForID (edit, pluginID))
                    {
                        edit.getUndoManager().beginNewTransaction();
                        builtin::setSidechainSource (*p, trackID.isValid() ? dynamic_cast<te::AudioTrack*> (te::findTrackForID (edit, trackID))
                                                                           : nullptr);
                    }
                };
            };

            m.addItem ("No Sidechain", true, current == nullptr, choose ({}));
            m.addSeparator();

            juce::PopupMenu channelsMenu, insertsMenu;
            for (auto* t : te::getAudioTracks (edit))
            {
                if (t == comp.getOwnerTrack())
                    continue;

                auto& menu = Project::isInsert (*t) ? insertsMenu : channelsMenu;
                menu.addItem (t->getName(), true, current == t, choose (t->itemID));
            }

            m.addSectionHeader ("Channels");
            for (juce::PopupMenu::MenuItemIterator it (channelsMenu); it.next();)
                m.addItem (it.getItem());

            if (insertsMenu.getNumItems() > 0)
            {
                m.addSectionHeader ("Inserts");
                for (juce::PopupMenu::MenuItemIterator it (insertsMenu); it.next();)
                    m.addItem (it.getItem());
            }

            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&sourceButton));
        }

        void drawTransfer (juce::Graphics& g, juce::Rectangle<float> r)
        {
            const auto& c = colours();
            r = r.withSizeKeepingCentre (r.getHeight() * 1.6f, r.getHeight()).reduced (6.0f);
            constexpr float lo = -60.0f;
            auto px = [&] (float db) { return juce::jmap (db, lo, 0.0f, r.getX(), r.getRight()); };
            auto py = [&] (float db) { return juce::jmap (db, lo, 0.0f, r.getBottom(), r.getY()); };

            g.setColour (c.separator);
            for (float db = lo; db <= 0.0f; db += 12.0f)
            {
                g.drawVerticalLine (juce::roundToInt (px (db)), r.getY(), r.getBottom());
                g.drawHorizontalLine (juce::roundToInt (py (db)), r.getX(), r.getRight());
            }

            g.setColour (c.border);
            g.drawLine ({ px (lo), py (lo), px (0.0f), py (0.0f) }, 1.0f);

            const auto threshold = juce::Decibels::gainToDecibels (comp.thresholdGain.getCurrentValue());
            const auto slope = comp.ratio.getCurrentValue();   // 1 / ratio
            const auto out = comp.outputDb.getCurrentValue();

            juce::Path curve;
            for (float db = lo; db <= 0.0f; db += 0.5f)
            {
                const auto y = juce::jlimit (lo, 0.0f, (db < threshold ? db : threshold + (db - threshold) * slope) + out);
                if (db == lo) curve.startNewSubPath (px (db), py (y));
                else          curve.lineTo (px (db), py (y));
            }

            g.setColour (c.accent);
            g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            g.setColour (c.textSecondary);
            g.setFont (fonts::regular (fonts::caption));
            g.drawText ("in", r.removeFromBottom (14).removeFromRight (20), juce::Justification::right, false);
            g.drawDashedLine ({ px (threshold), r.getY(), px (threshold), r.getBottom() }, std::array<float, 2> { 3.0f, 3.0f }.data(), 2);
        }
    };

    //==============================================================================
    class LimiterEditor  : public Editor
    {
    public:
        explicit LimiterEditor (LimiterPlugin& p) : Editor (p), limiter (p)
        {
            beginGroup ("Limiter");
            addKnob (p.inputParam, "Gain");
            addKnob (p.ceilingParam, "Ceiling");
            addKnob (p.releaseParam, "Release");

            auto* g = new Graph();
            g->draw = [this] (juce::Graphics& gr, juce::Rectangle<float> r) { drawReduction (gr, r); };
            graph.reset (g);
            addAndMakeVisible (*graph);
            graphHeight = 56;
            finishLayout();
        }

    private:
        LimiterPlugin& limiter;
        float shownReduction = 0.0f;
        juce::VBlankAttachment vblank { this, [this] { tick(); } };

        juce::String subtitle() override    { return juce::String::fromUTF8 ("Tune  \xc2\xb7  1.5 ms look-ahead"); }

        void tick()
        {
            // Fall back gently so the meter is readable; follow drops at once.
            const auto now = limiter.getGainReductionDb();
            const auto shown = now < shownReduction ? now : juce::jmin (0.0f, shownReduction + 0.6f);

            if (std::abs (shown - shownReduction) > 0.05f && graph != nullptr)
            {
                shownReduction = shown;
                graph->repaint();
            }
        }

        void drawReduction (juce::Graphics& g, juce::Rectangle<float> r)
        {
            const auto& c = colours();
            r = r.reduced (metrics::m, 0.0f);
            auto label = r.removeFromLeft (110.0f);

            g.setColour (c.textSecondary);
            g.setFont (fonts::medium (fonts::caption));
            g.drawText ("Gain reduction", label.removeFromTop (label.getHeight() * 0.5f), juce::Justification::bottomLeft, false);
            g.setColour (c.textPrimary);
            g.setFont (fonts::semibold (fonts::body));
            g.drawText (juce::String (shownReduction, 1) + " dB", label, juce::Justification::topLeft, false);

            auto bar = r.withSizeKeepingCentre (r.getWidth(), 8.0f);
            g.setColour (c.control);
            g.fillRoundedRectangle (bar, 4.0f);

            const auto amount = juce::jlimit (0.0f, 1.0f, -shownReduction / 24.0f);
            g.setColour (c.warning);
            g.fillRoundedRectangle (bar.removeFromLeft (bar.getWidth() * amount), 4.0f);
        }
    };

    //==============================================================================
    class ReverbEditor  : public Editor
    {
    public:
        explicit ReverbEditor (te::ReverbPlugin& p) : Editor (p)
        {
            beginGroup ("Room");
            addKnob (p.roomSizeParam, "Size");
            addKnob (p.dampParam, "Damping");
            addKnob (p.widthParam, "Width");
            beginGroup ("Mix");
            addKnob (p.wetParam, "Wet");
            addKnob (p.dryParam, "Dry");

            auto* mode = p.modeParam.get();
            addToggle ("Freeze", "Hold the reverb's tail indefinitely",
                       [mode] { return mode->getCurrentValue() >= 0.5f; },
                       [mode] (bool on) { mode->setParameter (on ? 1.0f : 0.0f, juce::sendNotification); });
            finishLayout();
        }
    };

    //==============================================================================
    class DelayEditor  : public Editor
    {
    public:
        explicit DelayEditor (StereoDelayPlugin& p) : Editor (p)
        {
            beginGroup ("Echo");
            addKnob (p.timeParam, "Time");
            addKnob (p.feedbackParam, "Feedback");
            addKnob (p.mixParam, "Mix");

            auto* delay = &p;
            addToggle ("Ping-Pong", "Bounce the echoes between left and right",
                       [delay] { return delay->pingPong.get(); },
                       [delay] (bool on) { delay->pingPong = on; });
            finishLayout();
        }
    };

    //==============================================================================
    class FilterEditor  : public Editor
    {
    public:
        explicit FilterEditor (te::LowPassPlugin& p) : Editor (p), filter (p)
        {
            beginGroup ("Filter");
            auto freq = p.frequency;
            const auto lo = 20.0f, hi = freq->valueRange.end;
            addKnob (freq, "Cutoff", false, Mapping { [lo, hi] (float v) { return std::log (juce::jmax (lo, v) / lo) / std::log (hi / lo); },
                                                      [lo, hi] (float t) { return lo * std::pow (hi / lo, t); } });

            auto* lp = &p;
            addToggle ("High-Pass", "Cut lows instead of highs",
                       [lp] { return ! lp->isLowPass(); },
                       [lp] (bool on) { lp->mode = on ? "highpass" : "lowpass"; });

            auto* g = new Graph();
            g->draw = [this] (juce::Graphics& gr, juce::Rectangle<float> r) { drawResponse (gr, r); };
            g->onDown = [this] (const juce::MouseEvent&) { beginUndoStep(); };
            g->onDrag = [this, g] (const juce::MouseEvent& e)
            {
                filter.frequency->setParameter (filter.frequency->valueRange.snapToLegalValue (hzForX (e.position.x, g->getLocalBounds().toFloat())),
                                                juce::sendNotification);
            };
            g->setTooltip ("Drag to move the cutoff");
            graph.reset (g);
            addAndMakeVisible (*graph);
            graphHeight = 140;
            finishLayout();
        }

    private:
        te::LowPassPlugin& filter;
        static constexpr float dbRange = 24.0f;

        double graphState() override    { return filter.frequency->getCurrentValue() * (filter.isLowPass() ? 1.0 : -1.0); }

        void drawResponse (juce::Graphics& g, juce::Rectangle<float> r)
        {
            drawFrequencyGrid (g, r, dbRange);
            const auto cutoff = filter.frequency->getCurrentValue();
            const bool low = filter.isLowPass();

            // A 12 dB/octave (second-order Butterworth) response.
            juce::Path curve;
            for (float x = r.getX(); x <= r.getRight(); x += 2.0f)
            {
                const auto ratio = std::pow (hzForX (x, r) / cutoff, 4.0f);
                const auto db = 10.0f * std::log10 ((low ? 1.0f : ratio) / (1.0f + ratio));
                const auto y = yForDb (juce::jmax (-dbRange * 1.5f, db), dbRange, r);
                if (x == r.getX()) curve.startNewSubPath (x, y);
                else               curve.lineTo (x, y);
            }

            strokeCurve (g, curve, r, r.getBottom());
        }
    };
}

//==============================================================================
std::unique_ptr<te::Plugin::EditorComponent> createEffectEditor (te::Plugin& p)
{
    if (auto* eq = dynamic_cast<te::EqualiserPlugin*> (&p))   return std::make_unique<EqEditor> (*eq);
    if (auto* c = dynamic_cast<te::CompressorPlugin*> (&p))   return std::make_unique<CompressorEditor> (*c);
    if (auto* l = dynamic_cast<LimiterPlugin*> (&p))          return std::make_unique<LimiterEditor> (*l);
    if (auto* r = dynamic_cast<te::ReverbPlugin*> (&p))       return std::make_unique<ReverbEditor> (*r);
    if (auto* d = dynamic_cast<StereoDelayPlugin*> (&p))      return std::make_unique<DelayEditor> (*d);
    if (auto* f = dynamic_cast<te::LowPassPlugin*> (&p))      return std::make_unique<FilterEditor> (*f);
    return {};
}

} // namespace tune::ui

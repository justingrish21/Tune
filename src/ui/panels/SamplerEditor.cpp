#include "SamplerEditor.h"
#include "ui/design/Theme.h"
#include "ui/controls/ParameterMenu.h"
#include "ui/design/Fonts.h"

namespace tune::ui
{
namespace
{
    constexpr int pad = 16, headerHeight = 44, waveHeight = 150, groupTitle = 22, knobSize = 46, labelHeight = 16;
    constexpr float markerGrab = 6.0f;

    const juce::String samplePrefix = "sample:";   // drags from the sample browser
}

SamplerEditor::SamplerEditor (SamplerPlugin& s, std::function<void (const juce::File&)> load)
    : sampler (s), loadFile (std::move (load))
{
    addKnob (sampler.rootParam, "Root");
    addKnob (sampler.tuneParam, "Pitch", true);
    addKnob (sampler.fineParam, "Fine", true);
    addKnob (sampler.volumeParam, "Volume");
    addKnob (sampler.attackParam, "Attack");
    addKnob (sampler.decayParam, "Decay");
    addKnob (sampler.sustainParam, "Sustain");
    addKnob (sampler.releaseParam, "Release");
    addKnob (sampler.cutoffParam, "Cutoff");
    addKnob (sampler.resonanceParam, "Resonance");

    loadButton.setTooltip ("Choose an audio file (or drop one on the waveform)");
    loadButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a sample", sampler.getSampleFile(), SamplerPlugin::getWildcard());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (fc.getResult() != juce::File())
                                      loadFile (fc.getResult());
                              });
    };
    addAndMakeVisible (loadButton);

    reverseButton.setClickingTogglesState (true);
    reverseButton.setTooltip ("Play the sample backwards");
    reverseButton.setToggleState (sampler.reverse.get(), juce::dontSendNotification);
    reverseButton.onClick = [this]
    {
        sampler.edit.getUndoManager().beginNewTransaction();
        sampler.reverse = reverseButton.getToggleState();
        repaint (waveArea.expanded (8, 0)); // the markers' grips reach past the edges
    };
    addAndMakeVisible (reverseButton);

    setSize (600, headerHeight + waveHeight + pad + groupTitle + knobSize + labelHeight + pad * 2);
    startTimerHz (15);
}

SamplerEditor::~SamplerEditor() = default;

SamplerEditor::LabelledKnob& SamplerEditor::addKnob (te::AutomatableParameter::Ptr param, const juce::String& label, bool bipolar)
{
    auto k = std::make_unique<LabelledKnob>();
    k->label = label;
    k->param = param;
    k->knob.bipolar = bipolar;

    auto* p = param.get();
    const auto range = p->valueRange;   // with its skew, so the knobs feel right (cutoff, times)
    k->knob.getValue = [p, range] { return range.convertTo0to1 (p->getCurrentValue()); };
    k->knob.setValue = [p, range] (float v) { p->setParameter (range.convertFrom0to1 (v), juce::sendNotification); };
    k->knob.format = [p, range] (float v) { return p->valueToString (range.convertFrom0to1 (v)); };
    k->knob.onEditStart = [this] { sampler.edit.getUndoManager().beginNewTransaction(); };
    k->knob.defaultValue = range.convertTo0to1 (p->getDefaultValue().value_or (p->getCurrentValue()));
    k->knob.onPopupMenu = [knob = &k->knob, param] { showParameterMenu (*knob, *param); };
    k->knob.setTooltip (p->getParameterName());
    k->knob.refresh();
    addAndMakeVisible (k->knob);

    knobs.push_back (std::move (k));
    return *knobs.back();
}

//==============================================================================
void SamplerEditor::resized()
{
    auto r = getLocalBounds().reduced (pad, 0);

    auto header = r.removeFromTop (headerHeight).withSizeKeepingCentre (r.getWidth(), 28);
    loadButton.setBounds (header.removeFromRight (84));
    header.removeFromRight (8);
    reverseButton.setBounds (header.removeFromRight (84));

    waveArea = r.removeFromTop (waveHeight);
    r.removeFromTop (pad);

    // Three groups: sample (4 knobs), envelope (4), filter (2).
    const int unit = r.getWidth() / 10;
    sampleGroup = r.removeFromLeft (unit * 4);
    envelopeGroup = r.removeFromLeft (unit * 4);
    filterGroup = r;

    layoutGroup (sampleGroup, 0, 4);
    layoutGroup (envelopeGroup, 4, 4);
    layoutGroup (filterGroup, 8, 2);
    updatePeaks();
}

void SamplerEditor::layoutGroup (juce::Rectangle<int> area, int firstKnob, int count)
{
    area.removeFromTop (groupTitle);
    const int w = area.getWidth() / count;

    for (int i = 0; i < count; ++i)
    {
        auto cell = area.removeFromLeft (w);
        knobs[(size_t) (firstKnob + i)]->knob.setBounds (cell.removeFromTop (knobSize).withSizeKeepingCentre (knobSize, knobSize));
    }
}

void SamplerEditor::updatePeaks()
{
    auto s = sampler.getSample();
    drawnSample = s.get();
    peaks.clear();

    if (s == nullptr || waveArea.getWidth() <= 0)
        return;

    const auto& audio = s->audio;
    const int columns = waveArea.getWidth();
    const auto perColumn = (double) audio.getNumSamples() / columns;
    peaks.reserve ((size_t) columns);

    for (int x = 0; x < columns; ++x)
    {
        const int from = (int) (x * perColumn);
        const int to = juce::jmax (from + 1, (int) ((x + 1) * perColumn));
        float lo = 0.0f, hi = 0.0f;

        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            auto range = juce::FloatVectorOperations::findMinAndMax (audio.getReadPointer (ch, from),
                                                                     juce::jmin (to, audio.getNumSamples()) - from);
            lo = juce::jmin (lo, range.getStart());
            hi = juce::jmax (hi, range.getEnd());
        }

        peaks.emplace_back (lo, hi);
    }
}

float SamplerEditor::markerX (float fraction) const
{
    return (float) waveArea.getX() + juce::jlimit (0.0f, 1.0f, fraction) * (float) waveArea.getWidth();
}

SamplerEditor::Marker SamplerEditor::markerAt (juce::Point<float> p) const
{
    if (! waveArea.toFloat().expanded (markerGrab, 0).contains (p) || drawnSample == nullptr)
        return Marker::none;

    const auto ds = std::abs (p.x - markerX (sampler.startParam->getCurrentValue()));
    const auto de = std::abs (p.x - markerX (sampler.endParam->getCurrentValue()));

    if (juce::jmin (ds, de) > markerGrab)
        return Marker::none;

    return ds <= de ? Marker::start : Marker::end;
}

//==============================================================================
void SamplerEditor::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.panel);

    // Header: the sample's name, or how to get one.
    auto header = getLocalBounds().reduced (pad, 0).removeFromTop (headerHeight);
    header.removeFromRight (84 * 2 + 8 + 12);
    const auto file = sampler.getSampleFile();
    g.setColour (c.textPrimary);
    g.setFont (fonts::semibold (fonts::title));
    g.drawText (file != juce::File() ? file.getFileNameWithoutExtension() : juce::String ("No sample"),
                header.removeFromTop (headerHeight / 2 + 6).withTrimmedTop (8), juce::Justification::bottomLeft, true);

    g.setColour (sampler.getLoadError().isNotEmpty() ? c.danger : c.textSecondary);
    g.setFont (fonts::regular (fonts::caption));
    juce::String detail = sampler.getLoadError();

    if (detail.isEmpty())
    {
        if (auto s = sampler.getSample())
        {
            const juce::String dot (juce::CharPointer_UTF8 ("  \xc2\xb7  "));
            detail = juce::String (s->lengthSeconds(), 2) + " s" + dot + juce::String (s->sampleRate / 1000.0, 1)
                       + " kHz" + dot + (s->audio.getNumChannels() > 1 ? "Stereo" : "Mono");
        }
        else
            detail = "Drop an audio file here, or click Load.";
    }

    g.drawText (detail, header, juce::Justification::topLeft, true);

    // Waveform.
    const auto wave = waveArea.toFloat();
    g.setColour (c.sunken);
    g.fillRoundedRectangle (wave, 6.0f);

    if (dropHighlight)
    {
        g.setColour (c.accent);
        g.drawRoundedRectangle (wave.reduced (1.0f), 6.0f, 2.0f);
    }

    if (! peaks.empty())
    {
        const auto mid = wave.getCentreY();
        const auto half = wave.getHeight() * 0.45f;
        const auto startX = markerX (sampler.startParam->getCurrentValue());
        const auto endX = markerX (sampler.endParam->getCurrentValue());
        const bool backwards = sampler.reverse.get();

        for (int x = 0; x < (int) peaks.size(); ++x)
        {
            // Drawn as it will play: mirrored when reversed.
            const auto& [lo, hi] = peaks[(size_t) (backwards ? (int) peaks.size() - 1 - x : x)];
            const auto px = wave.getX() + (float) x;
            const bool inside = px >= startX && px <= endX;
            g.setColour (inside ? c.accent : c.textTertiary.withAlpha (0.5f));
            g.drawVerticalLine ((int) px, mid - hi * half, mid - lo * half + 1.0f);
        }

        // Dim outside the region, then the markers.
        g.setColour (c.panel.withAlpha (0.45f));
        g.fillRect (juce::Rectangle<float> (wave.getX(), wave.getY(), startX - wave.getX(), wave.getHeight()));
        g.fillRect (juce::Rectangle<float> (endX, wave.getY(), wave.getRight() - endX, wave.getHeight()));

        // Slices: a line at each, with the key that plays it.
        const auto slices = sampler.getSlices();
        const int root = juce::roundToInt (sampler.rootParam->getCurrentValue());
        g.setFont (fonts::medium (fonts::caption));

        for (int i = 0; i < slices.size(); ++i)
        {
            const auto x = markerX (slices[i]);
            const auto next = i + 1 < slices.size() ? markerX (slices[i + 1]) : endX;
            g.setColour (c.textPrimary.withAlpha (0.55f));

            if (i > 0)
                g.fillRect (juce::Rectangle<float> (x - 0.5f, wave.getY(), 1.0f, wave.getHeight()));

            if (next - x > 22.0f)
                g.drawText (juce::MidiMessage::getMidiNoteName (root + i, true, true, 5),
                            juce::Rectangle<float> (x + 3.0f, wave.getBottom() - 16.0f, next - x - 4.0f, 14.0f),
                            juce::Justification::centredLeft, false);
        }

        for (auto [x, marker] : { std::pair { startX, Marker::start }, std::pair { endX, Marker::end } })
        {
            const bool active = hovering == marker || dragging == marker;
            g.setColour (active ? c.accentHover : c.accent);
            g.fillRect (juce::Rectangle<float> (x - 1.0f, wave.getY(), 2.0f, wave.getHeight()));
            const auto grip = juce::Rectangle<float> (10.0f, 14.0f).withCentre ({ x, wave.getY() + 9.0f });
            g.fillRoundedRectangle (grip, 3.0f);
        }
    }
    else
    {
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawText ("Drop a sample here", waveArea, juce::Justification::centred, false);
    }

    // Group titles and knob labels.
    g.setFont (fonts::semibold (fonts::caption));
    for (auto [area, title] : { std::pair { sampleGroup, "SAMPLE" }, std::pair { envelopeGroup, "ENVELOPE" },
                                std::pair { filterGroup, "FILTER" } })
    {
        g.setColour (c.textSecondary);
        g.drawText (title, area.withHeight (groupTitle).reduced (6, 0), juce::Justification::centredLeft, false);
    }

    g.setFont (fonts::regular (fonts::caption));
    g.setColour (c.textSecondary);
    for (auto& k : knobs)
        g.drawText (k->label, k->knob.getBounds().translated (0, knobSize).withHeight (labelHeight).expanded (20, 0),
                    juce::Justification::centred, false);
}

//==============================================================================
void SamplerEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto m = markerAt (e.position);

    if (m != hovering)
    {
        hovering = m;
        setMouseCursor (m != Marker::none ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        repaint (waveArea.expanded (8, 0)); // the markers' grips reach past the edges
    }
}

void SamplerEditor::mouseDown (const juce::MouseEvent& e)
{
    dragging = markerAt (e.position);

    if (dragging != Marker::none)
        sampler.edit.getUndoManager().beginNewTransaction();
}

void SamplerEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == Marker::none || waveArea.getWidth() <= 0)
        return;

    auto fraction = juce::jlimit (0.0f, 1.0f, (e.position.x - (float) waveArea.getX()) / (float) waveArea.getWidth());
    const auto gap = 1.0f / (float) waveArea.getWidth();

    if (dragging == Marker::start)
        sampler.startParam->setParameter (juce::jmin (fraction, sampler.endParam->getCurrentValue() - gap), juce::sendNotification);
    else
        sampler.endParam->setParameter (juce::jmax (fraction, sampler.startParam->getCurrentValue() + gap), juce::sendNotification);

    repaint (waveArea.expanded (8, 0)); // the markers' grips reach past the edges
}

void SamplerEditor::mouseUp (const juce::MouseEvent&)
{
    dragging = Marker::none;
    repaint (waveArea.expanded (8, 0)); // the markers' grips reach past the edges
}

//==============================================================================
bool SamplerEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && SamplerPlugin::canLoad (juce::File (files[0]));
}

void SamplerEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dropHighlight = false;
    repaint();

    if (! files.isEmpty())
        loadFile (juce::File (files[0]));
}

bool SamplerEditor::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith (samplePrefix);
}

void SamplerEditor::itemDropped (const SourceDetails& d)
{
    loadFile (juce::File (d.description.toString().fromFirstOccurrenceOf (samplePrefix, false, false)));
}

void SamplerEditor::timerCallback()
{
    for (auto& k : knobs)
        k->knob.refresh();

    reverseButton.setToggleState (sampler.reverse.get(), juce::dontSendNotification);

    if (sampler.getSample().get() != drawnSample)
    {
        updatePeaks();
        repaint();
    }
    else
    {
        repaint (waveArea.expanded (8, 0)); // the markers' grips reach past the edges // markers follow undo and automation
    }
}

} // namespace tune::ui

#include "Project.h"
#include "ProjectIDs.h"
#include "TuneEngine.h"

namespace tune
{
//==============================================================================
bool Project::isAutomationTrack (const te::Track& t)
{
    return t.state.getProperty (ids::tuneAutomation, false);
}

juce::Array<te::AudioTrack*> Project::getAutomationTracks() const
{
    juce::Array<te::AudioTrack*> result;

    for (auto* t : te::getAudioTracks (*edit))
        if (isAutomationTrack (*t))
            result.add (t);

    return result;
}

te::AutomatableParameter* Project::getAutomationParameter (const te::AudioTrack& track) const
{
    return findParameter (te::EditItemID::fromVar (track.state[ids::tuneAutoTarget]),
                          track.state[ids::tuneAutoParam].toString());
}

te::AutomatableParameter* Project::findParameter (te::EditItemID pluginID, const juce::String& paramID) const
{
    auto plugin = edit->getPluginCache().getPluginFor (pluginID);

    if (plugin == nullptr)
        if (auto master = edit->getMasterVolumePlugin(); master != nullptr && master->itemID == pluginID)
            plugin = master;

    if (plugin == nullptr)
        return nullptr;

    return plugin->getAutomatableParameterByID (paramID).get();
}

juce::String Project::describeParameter (const te::AutomatableParameter& param) const
{
    auto* plugin = param.getPlugin();

    if (plugin == nullptr)
        return param.getParameterName();

    if (dynamic_cast<te::VolumeAndPanPlugin*> (plugin) != nullptr)
    {
        const bool master = plugin == edit->getMasterVolumePlugin().get();
        auto* track = plugin->getOwnerTrack();
        const auto owner = master || track == nullptr ? juce::String ("Master") : track->getName();
        return owner + " " + param.getParameterName();
    }

    return plugin->getName() + " " + param.getParameterName();
}

//==============================================================================
static double automationLength (const juce::ValueTree& track, double fallback)
{
    return juce::jmax (0.0625, (double) track.getProperty (ids::tuneAutoLength, fallback));
}

double Project::getAutomationLength (const te::AudioTrack& track) const
{
    return automationLength (track.state, getBeatsPerBar());
}

juce::Array<Project::AutomationPoint> Project::getAutomationPoints (const te::AudioTrack& track) const
{
    juce::Array<AutomationPoint> points;

    for (auto p : track.state.getChildWithName (ids::TUNEPOINTS))
        points.add ({ (double) p[ids::b], (float) p[ids::v], (float) p[ids::c] });

    return points;
}

static juce::Array<Project::AutomationPoint> tidy (juce::Array<Project::AutomationPoint> points, double length)
{
    for (auto& p : points)
    {
        p.beat = juce::jlimit (0.0, length, p.beat);
        p.value = juce::jlimit (0.0f, 1.0f, p.value);
        p.curve = juce::jlimit (-1.0f, 1.0f, p.curve);
    }

    // Stable, so two points on one beat (a jump) keep their order.
    std::stable_sort (points.begin(), points.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
    return points;
}

void Project::writeAutomationCurve (te::Clip& clip, te::AutomatableParameter& param, const juce::Array<AutomationPoint>& points)
{
    auto* um = &edit->getUndoManager();
    auto* list = clip.getAutomationCurveList (true);

    if (list == nullptr)
        return;

    auto items = list->getItems();
    auto modifier = items.empty() ? list->addCurve (param) : items.front();

    if (modifier == nullptr)
        return;

    auto& curve = modifier->getCurve (te::CurveModifierType::absolute).curve;
    const auto range = param.valueRange;
    auto valueOf = [&] (float v) { return range.convertFrom0to1 (v); };

    if (curve.getNumPoints() == points.size())
    {
        // Same shape: move the points (a drag stays a run of property changes).
        for (int i = 0; i < points.size(); ++i)
        {
            const auto& p = points.getReference (i);
            const auto pos = te::BeatPosition::fromBeats (p.beat);

            if (std::abs (te::toUnderlying (curve.getPointPosition (i)) - p.beat) > 1.0e-9)
                curve.setPointPosition (i, pos, um);

            if (std::abs (curve.getPointValue (i) - valueOf (p.value)) > 1.0e-6f)
                curve.setPointValue (i, valueOf (p.value), um);

            if (std::abs (curve.getPointCurve (i) - p.curve) > 1.0e-6f)
                curve.setCurveValue (i, p.curve, um);
        }

        return;
    }

    curve.clear (um);

    for (auto& p : points)
        curve.addPoint (te::BeatPosition::fromBeats (p.beat), valueOf (p.value), p.curve, um);
}

void Project::setAutomationPoints (te::AudioTrack& track, juce::Array<AutomationPoint> points)
{
    points = tidy (std::move (points), getAutomationLength (track));

    if (points == getAutomationPoints (track))
        return;

    auto* um = &edit->getUndoManager();
    auto tree = track.state.getChildWithName (ids::TUNEPOINTS);

    if (! tree.isValid())
    {
        tree = juce::ValueTree (ids::TUNEPOINTS);
        track.state.appendChild (tree, um);
    }

    if (tree.getNumChildren() == points.size())
    {
        for (int i = 0; i < points.size(); ++i)
        {
            auto child = tree.getChild (i);
            const auto& p = points.getReference (i);
            child.setProperty (ids::b, p.beat, um);
            child.setProperty (ids::v, p.value, um);
            child.setProperty (ids::c, p.curve, um);
        }
    }
    else
    {
        tree.removeAllChildren (um);

        for (auto& p : points)
            tree.appendChild (juce::ValueTree (ids::POINT, { { ids::b, p.beat }, { ids::v, p.value }, { ids::c, p.curve } }), um);
    }

    if (auto* param = getAutomationParameter (track))
        for (auto* clip : track.getClips())
            writeAutomationCurve (*clip, *param, track.isMuted (false) ? juce::Array<AutomationPoint>() : points);

    playlistDirty = true;
    triggerAsyncUpdate();
}

void Project::setAutomationLength (te::AudioTrack& track, double beats)
{
    beats = juce::jmax (getStepLength().inBeats(), beats);

    if (std::abs (beats - getAutomationLength (track)) < 1.0e-9)
        return;

    track.state.setProperty (ids::tuneAutoLength, beats, &edit->getUndoManager());

    // Points past the new end go; one is left at the end so the curve keeps its value there.
    auto points = getAutomationPoints (track);
    juce::Array<AutomationPoint> kept;

    for (auto& p : points)
        if (p.beat <= beats + 1.0e-9)
            kept.add (p);

    if (kept.size() < points.size())
    {
        kept.add ({ beats, getAutomationValueAt (track, beats), 0.0f });
        setAutomationPoints (track, kept);
    }

    syncTimeline();
    playlistDirty = transportDirty = true;
    triggerAsyncUpdate();
}

juce::Array<float> Project::getAutomationShape (const te::AudioTrack& track, double fromBeat, double toBeat, int numValues) const
{
    juce::Array<float> values;
    const auto points = getAutomationPoints (track);

    if (points.isEmpty() || numValues <= 0)
        return values;

    // Tracktion's own curve maths (bends are beziers), on the 0..1 values: what plays, and
    // the same whether or not the channel is muted.
    te::AutomationCurve curve (*edit, te::AutomationCurve::TimeBase::beats);

    for (auto& p : points)
        curve.addPoint (te::BeatPosition::fromBeats (p.beat), p.value, p.curve, nullptr);

    values.ensureStorageAllocated (numValues);

    for (int i = 0; i < numValues; ++i)
    {
        const auto beat = numValues == 1 ? fromBeat : fromBeat + (toBeat - fromBeat) * i / (numValues - 1);
        const auto v = curve.getValueAt (te::EditPosition (te::BeatPosition::fromBeats (beat)), points.getFirst().value);
        values.add (juce::jlimit (0.0f, 1.0f, v));
    }

    return values;
}

float Project::getAutomationValueAt (const te::AudioTrack& track, double beat) const
{
    const auto v = getAutomationShape (track, beat, beat, 1);
    return v.isEmpty() ? 0.0f : v.getFirst();
}

void Project::setAutomationMuted (te::AudioTrack& track, bool muted)
{
    if (! isAutomationTrack (track) || track.isMuted (false) == muted)
        return;

    // Through the undo manager (Tracktion's setMute isn't undoable), so undo keeps the mute and
    // the curves in step.
    track.state.setProperty (te::IDs::mute, muted, &edit->getUndoManager());

    if (auto* param = getAutomationParameter (track))
        for (auto* clip : track.getClips())
            writeAutomationCurve (*clip, *param, muted ? juce::Array<AutomationPoint>() : getAutomationPoints (track));

    playlistDirty = true;
    triggerAsyncUpdate();
}

//==============================================================================
bool Project::isAutomationClip (const te::Clip& clip)
{
    return clip.state.getProperty (ids::tuneAutoClip, false);
}

juce::Array<te::MidiClip*> Project::getAutomationClips() const
{
    juce::Array<te::MidiClip*> result;

    for (auto* track : getAutomationTracks())
        for (auto* clip : track->getClips())
            if (isAutomationClip (*clip))
                if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                    result.add (midi);

    return result;
}

double Project::getAutomationClipStart (const te::Clip& clip) const
{
    return (double) clip.state.getProperty (ids::tuneAutoStart, 0.0);
}

te::MidiClip* Project::addAutomationClipTree (te::AudioTrack& track, const juce::ValueTree& props)
{
    auto* um = &edit->getUndoManager();
    const auto length = getAutomationLength (track);
    const auto start = edit->tempoSequence.toTime (te::BeatPosition::fromBeats ((double) props.getProperty (ids::tuneAutoStart, 0.0)));
    const auto end = edit->tempoSequence.toTime (te::BeatPosition::fromBeats ((double) props.getProperty (ids::tuneAutoStart, 0.0) + length));
    auto clip = track.insertMIDIClip ({ start, end }, nullptr);

    if (clip == nullptr)
        return nullptr;

    for (int i = 0; i < props.getNumProperties(); ++i)
        clip->state.setProperty (props.getPropertyName (i), props.getProperty (props.getPropertyName (i)), um);

    clip->setName (track.getName());

    if (auto* param = getAutomationParameter (track))
        writeAutomationCurve (*clip, *param, track.isMuted (false) ? juce::Array<AutomationPoint>() : getAutomationPoints (track));

    return clip.get();
}

te::MidiClip* Project::addAutomationClip (te::AudioTrack& track, int lane, double startBeats)
{
    juce::ValueTree props ("PROPS");
    props.setProperty (ids::tuneAutoClip, true, nullptr);
    props.setProperty (ids::tuneLane, juce::jlimit (0, maxLanes - 1, lane), nullptr);
    props.setProperty (ids::tuneAutoStart, juce::jmax (0.0, startBeats), nullptr);

    auto* clip = addAutomationClipTree (track, props);
    syncTimeline();
    playlistDirty = transportDirty = true;
    triggerAsyncUpdate();
    return clip;
}

void Project::moveAutomationClip (te::Clip& clip, int lane, double startBeats)
{
    auto* um = &edit->getUndoManager();
    lane = juce::jlimit (0, maxLanes - 1, lane);
    startBeats = juce::jmax (0.0, startBeats);

    if (getAudioClipLane (clip) != lane)
        clip.state.setProperty (ids::tuneLane, lane, um);

    if (std::abs (getAutomationClipStart (clip) - startBeats) > 1.0e-9)
        clip.state.setProperty (ids::tuneAutoStart, startBeats, um);
}

void Project::removeAutomationClip (te::Clip& clip)
{
    clip.removeFromParent();
}

int Project::getFirstEmptyLane() const
{
    juce::BigInteger used;

    for (auto& p : getPlacements())
        used.setBit (p.lane);

    for (auto* c : getAudioClips())
        used.setBit (getAudioClipLane (*c));

    for (auto* c : getAutomationClips())
        used.setBit (getAudioClipLane (*c));

    for (int lane = 0; lane < maxLanes; ++lane)
        if (! used[lane])
            return lane;

    return maxLanes - 1;
}

//==============================================================================
void Project::syncAutomationPatternCopies()
{
    auto* um = &edit->getUndoManager();
    const auto patterns = getPatternIds();

    for (auto* track : getAutomationTracks())
    {
        juce::Array<int> present;

        for (auto* clip : track->getClips())
        {
            if (! clip->state.hasProperty (ids::tuneAutoPattern))
                continue;

            const int pattern = clip->state[ids::tuneAutoPattern];

            if (patterns.contains (pattern) && ! present.contains (pattern))
                present.add (pattern);
            else
                clip->state.getParent().removeChild (clip->state, um);
        }

        for (auto pattern : patterns)
        {
            if (present.contains (pattern))
                continue;

            juce::ValueTree props ("PROPS");
            props.setProperty (ids::tuneAutoPattern, pattern, nullptr);
            addAutomationClipTree (*track, props);
        }
    }

    syncTimeline();
}

te::AudioTrack* Project::createAutomation (te::AutomatableParameter& param, int lane, double startBeats, juce::String& error)
{
    auto* plugin = param.getPlugin();

    if (plugin == nullptr)
    {
        error = "That control can't be automated.";
        return nullptr;
    }

    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);

    if (track == nullptr)
    {
        error = "This project can't hold any more tracks.";
        return nullptr;
    }

    auto* um = &edit->getUndoManager();
    const auto length = getBeatsPerBar();
    track->state.setProperty (ids::tuneAutomation, true, um);
    track->state.setProperty (ids::tuneAutoTarget, plugin->itemID.toVar(), um);
    track->state.setProperty (ids::tuneAutoParam, param.paramID, um);
    track->state.setProperty (ids::tuneAutoLength, length, um);
    track->setName (describeParameter (param));
    setChannelGroup (*track, getShownChannelGroup());   // joins the group shown, like a new channel

    const auto palette = getChannelPalette();
    track->setColour (palette[(getChannels().size() + getAudioTracks().size() + getAutomationTracks().size()) % palette.size()]);

    // Flat at where the control is now.
    const auto now = juce::jlimit (0.0f, 1.0f, param.valueRange.convertTo0to1 (param.getCurrentBaseValue()));
    juce::ValueTree points (ids::TUNEPOINTS);
    points.appendChild (juce::ValueTree (ids::POINT, { { ids::b, 0.0 }, { ids::v, now }, { ids::c, 0.0f } }), nullptr);
    points.appendChild (juce::ValueTree (ids::POINT, { { ids::b, length }, { ids::v, now }, { ids::c, 0.0f } }), nullptr);
    track->state.appendChild (points, um);

    addAutomationClip (*track, lane, startBeats);
    syncAutomationPatternCopies();

    structureDirty = playlistDirty = true;
    triggerAsyncUpdate();
    return track.get();
}

//==============================================================================
// Controller links. Tracktion numbers a plain CC as 0x10000 + its number (higher ranges are
// RPN/NRPN and channel pressure); links keep Tracktion's number and show the CC.
static constexpr const char* globalLinksKey = "tune.controllerLinks";

static juce::String describeController (int controller)
{
    if (controller >= 0x10000 && controller < 0x10080)
        return "CC " + juce::String (controller - 0x10000);

    if (controller == 0x40000)
        return "channel pressure";

    return "controller " + juce::String (controller);
}

// Read on every controller move, so parsed only when the setting changed. A copy, so callers
// can edit it and save it back.
static juce::ValueTree loadGlobalLinks (TuneEngine& engine)
{
    static juce::String lastText;
    static juce::ValueTree lastLinks;
    const auto text = engine.getSettings().getValue (globalLinksKey);

    if (text != lastText || ! lastLinks.isValid())
    {
        lastText = text;
        auto xml = juce::parseXML (text);
        lastLinks = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();

        if (! lastLinks.hasType (ids::LINKS))
            lastLinks = juce::ValueTree (ids::LINKS);
    }

    return lastLinks.createCopy();
}

static void saveGlobalLinks (TuneEngine& engine, const juce::ValueTree& links)
{
    engine.getSettings().setValue (globalLinksKey, links.toXmlString (juce::XmlElement::TextFormat().singleLine()));
}

juce::String Project::roleOf (te::AutomatableParameter& param) const
{
    auto* plugin = param.getPlugin();

    if (plugin == nullptr)
        return {};

    if (plugin == edit->getMasterVolumePlugin().get())
        return "master";

    auto* track = dynamic_cast<te::AudioTrack*> (plugin->getOwnerTrack());

    if (track == nullptr || ! getChannels().contains (track))
        return {};

    if (plugin == track->getVolumePlugin())
        return "channel";

    if (plugin == getInstrument (*track))
        return "instrument";

    return {};
}

te::AutomatableParameter* Project::parameterForRole (const juce::String& role, const juce::String& paramID) const
{
    te::Plugin* plugin = nullptr;

    if (role == "master")
        plugin = edit->getMasterVolumePlugin().get();
    else if (auto* channel = getSelectedChannel())
        plugin = role == "channel" ? static_cast<te::Plugin*> (channel->getVolumePlugin())
               : role == "instrument" ? getInstrument (*channel) : nullptr;

    return plugin != nullptr ? plugin->getAutomatableParameterByID (paramID).get() : nullptr;
}

bool Project::canLinkForAllProjects (te::AutomatableParameter& param) const
{
    return roleOf (param).isNotEmpty();
}

void Project::startLinkingController (te::AutomatableParameter& param, bool allProjects)
{
    if (auto* plugin = param.getPlugin())
    {
        linkingPlugin = plugin->itemID;
        linkingParam = param.paramID;
        linkingAllProjects = allProjects && canLinkForAllProjects (param);
    }
}

void Project::cancelLinkingController()
{
    linkingPlugin = {};
    linkingParam = {};
}

te::AutomatableParameter* Project::getParameterBeingLinked() const
{
    return linkingParam.isNotEmpty() ? findParameter (linkingPlugin, linkingParam) : nullptr;
}

// A global link names the instrument's type too, so a Surge knob doesn't move a sampler's.
static juce::String instrumentKind (te::AutomatableParameter& param)
{
    auto* plugin = param.getPlugin();
    return plugin != nullptr ? plugin->getIdentifierString() : juce::String();
}

static juce::ValueTree findGlobalLink (const juce::ValueTree& links, const juce::String& role,
                                       const juce::String& kind, const juce::String& paramID)
{
    for (auto link : links)
        if (link[ids::role].toString() == role && link[ids::param].toString() == paramID
             && (role != "instrument" || link[ids::plugin].toString() == kind))
            return link;

    return {};
}

std::optional<Project::ControllerLink> Project::getControllerLink (te::AutomatableParameter& param) const
{
    if (auto* plugin = param.getPlugin())
        for (auto link : tuneState.getChildWithName (ids::LINKS))
            if (te::EditItemID::fromVar (link[ids::plugin]) == plugin->itemID && link[ids::param].toString() == param.paramID)
                return ControllerLink { (int) link[ids::midiChannel], (int) link[ids::controller], false };

    if (const auto role = roleOf (param); role.isNotEmpty())
        if (auto link = findGlobalLink (loadGlobalLinks (tuneEngine), role, instrumentKind (param), param.paramID); link.isValid())
            return ControllerLink { (int) link[ids::midiChannel], (int) link[ids::controller], true };

    return std::nullopt;
}

void Project::unlinkController (te::AutomatableParameter& param)
{
    auto* plugin = param.getPlugin();

    if (plugin == nullptr)
        return;

    auto links = tuneState.getChildWithName (ids::LINKS);

    for (int i = links.getNumChildren(); --i >= 0;)
        if (te::EditItemID::fromVar (links.getChild (i)[ids::plugin]) == plugin->itemID
             && links.getChild (i)[ids::param].toString() == param.paramID)
        {
            links.removeChild (i, &edit->getUndoManager());
            break;
        }

    if (const auto role = roleOf (param); role.isNotEmpty())
    {
        auto global = loadGlobalLinks (tuneEngine);

        if (auto link = findGlobalLink (global, role, instrumentKind (param), param.paramID); link.isValid())
        {
            global.removeChild (link, nullptr);
            saveGlobalLinks (tuneEngine, global);
        }
    }
}

bool Project::handleControllerMove (int controller, float value, int channel)
{
    if (auto* param = getParameterBeingLinked())
    {
        const bool allProjects = linkingAllProjects;
        cancelLinkingController();
        unlinkController (*param);

        if (allProjects)
        {
            auto global = loadGlobalLinks (tuneEngine);
            juce::ValueTree link (ids::LINK);
            link.setProperty (ids::midiChannel, channel, nullptr)
                .setProperty (ids::controller, controller, nullptr)
                .setProperty (ids::role, roleOf (*param), nullptr)
                .setProperty (ids::plugin, instrumentKind (*param), nullptr)
                .setProperty (ids::param, param->paramID, nullptr);
            global.appendChild (link, nullptr);
            saveGlobalLinks (tuneEngine, global);
        }
        else
        {
            auto* um = &edit->getUndoManager();
            auto links = tuneState.getChildWithName (ids::LINKS);

            if (! links.isValid())
            {
                links = juce::ValueTree (ids::LINKS);
                tuneState.appendChild (links, um);
            }

            juce::ValueTree link (ids::LINK);
            link.setProperty (ids::midiChannel, channel, nullptr)
                .setProperty (ids::controller, controller, nullptr)
                .setProperty (ids::plugin, param->getPlugin()->itemID.toVar(), nullptr)
                .setProperty (ids::param, param->paramID, nullptr);
            links.appendChild (link, um);
        }

        param->midiControllerMoved (value);

        if (onControllerLinked)
            onControllerLinked (describeParameter (*param) + " is linked to " + describeController (controller)
                                + (allProjects ? " in every project." : "."));

        return true;
    }

    // Project links first; a parameter they move isn't moved again by a global link.
    juce::Array<te::AutomatableParameter*> moved;

    for (auto link : tuneState.getChildWithName (ids::LINKS))
        if ((int) link[ids::controller] == controller && (int) link[ids::midiChannel] == channel)
            if (auto* param = findParameter (te::EditItemID::fromVar (link[ids::plugin]), link[ids::param].toString()))
                if (! moved.contains (param))
                {
                    param->midiControllerMoved (value);
                    moved.add (param);
                }

    for (auto link : loadGlobalLinks (tuneEngine))
        if ((int) link[ids::controller] == controller && (int) link[ids::midiChannel] == channel)
            if (auto* param = parameterForRole (link[ids::role].toString(), link[ids::param].toString()))
                if (! moved.contains (param)
                     && (link[ids::role].toString() != "instrument" || instrumentKind (*param) == link[ids::plugin].toString()))
                {
                    param->midiControllerMoved (value);
                    moved.add (param);
                }

    return ! moved.isEmpty();
}

} // namespace tune

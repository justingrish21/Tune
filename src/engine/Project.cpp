#include "Project.h"
#include "SamplerPlugin.h"
#include "ProjectIDs.h"
#include "TuneEngine.h"
#include "PluginCatalog.h"
#include "Music.h"
#include "EffectChains.h"

namespace tune
{
static const juce::Colour channelColours[] =
{
    // Daylight: saturated enough to read on white.
    juce::Colour (0xff2f6bff), juce::Colour (0xffe8590c), juce::Colour (0xff12a06a), juce::Colour (0xff7a4dff),
    juce::Colour (0xffc99700), juce::Colour (0xff0a8fb8), juce::Colour (0xffd6336c)
};

juce::Array<juce::Colour> Project::getChannelPalette()
{
    return juce::Array<juce::Colour> (channelColours, juce::numElementsInArray (channelColours));
}

static bool isValidEditFile (const juce::File& f, juce::String& error)
{
    if (! f.existsAsFile())
    {
        error = "The file \"" + f.getFullPathName() + "\" doesn't exist.";
        return false;
    }

    auto xml = juce::parseXML (f);

    if (xml == nullptr || ! xml->hasTagName (te::IDs::EDIT.toString()))
    {
        error = "\"" + f.getFileName() + "\" isn't a Tune project, or it is damaged.";
        return false;
    }

    return true;
}

//==============================================================================
std::unique_ptr<Project> Project::createNew (TuneEngine& engine)
{
    auto edit = te::createEmptyEdit (engine.get(), juce::File());

    // Tracktion starts new Edits with an audio track; Tune starts with no channels.
    for (auto* t : te::getAudioTracks (*edit))
        edit->deleteTrack (t);

    // Like FL's pattern mode, a new project loops its pattern.
    edit->getTransport().looping = true;

    return std::unique_ptr<Project> (new Project (engine, std::move (edit), {}));
}

std::unique_ptr<Project> Project::load (TuneEngine& engine, const juce::File& f, juce::String& error)
{
    if (! isValidEditFile (f, error))
        return {};

    auto edit = te::loadEditFromFile (engine.get(), f);

    if (edit == nullptr)
    {
        error = "Couldn't open \"" + f.getFileName() + "\".";
        return {};
    }

    return std::unique_ptr<Project> (new Project (engine, std::move (edit), f));
}

std::unique_ptr<Project> Project::loadRecovered (TuneEngine& engine, const juce::File& autosave,
                                                 const juce::File& original, juce::String& error)
{
    auto p = load (engine, autosave, error);

    if (p != nullptr)
    {
        p->file = original;
        p->forceUnsaved = true;
    }

    return p;
}

std::unique_ptr<Project> Project::createFromTemplate (TuneEngine& engine, const juce::File& templateFile, juce::String& error)
{
    if (! isValidEditFile (templateFile, error))
        return {};

    auto state = te::loadEditFromFile (engine.get(), templateFile, te::ProjectItemID {});
    state.setProperty (te::IDs::projectID, te::ProjectItemID::createNewID (te::ProjectID {}).toString(), nullptr);

    auto edit = te::loadEditFromState (engine.get(), state);

    if (edit == nullptr)
    {
        error = "Couldn't open the template \"" + templateFile.getFileNameWithoutExtension() + "\".";
        return {};
    }

    return std::unique_ptr<Project> (new Project (engine, std::move (edit), juce::File()));
}

Project::Project (TuneEngine& e, std::unique_ptr<te::Edit> ed, juce::File f)
    : tuneEngine (e), edit (std::move (ed)), file (std::move (f))
{
    edit->editFileRetriever = [this] { return file; };
    edit->playInStopEnabled = true;
    edit->clickTrackEmphasiseBars = true;

    initialiseTuneState();
    ensureMasterMeter();

    // Patterns always loop; the song loops if isLoopEnabled().
    edit->getTransport().looping = playMode == PlayMode::pattern || isLoopEnabled();
    syncTimeline();
    edit->getTransport().setPosition (getPlayRange().getStart());

    if (auto channels = getChannels(); ! channels.isEmpty())
        selectedChannelID = channels.getFirst()->itemID;

    // Opening a project must not leave anything to undo or flag it as edited.
    edit->getUndoManager().clearUndoHistory();
    edit->resetChangedStatus();

    edit->getTransport().ensureContextAllocated();
    edit->state.addListener (this);

    // MIDI controller moves reach this Edit's mappings once it is the focused one.
    edit->getParameterControlMappings().onControllerMoved = [this] (int controller, float value, int channel)
    {
        return handleControllerMove (controller, value, channel);
    };

    if (auto* b = dynamic_cast<BasicUIBehaviour*> (&edit->engine.getUIBehaviour()))
        b->focusedEdit = edit.get();
}

Project::~Project()
{
    if (auto* b = dynamic_cast<BasicUIBehaviour*> (&edit->engine.getUIBehaviour()); b != nullptr && b->focusedEdit == edit.get())
        b->focusedEdit = nullptr;

    edit->getParameterControlMappings().onControllerMoved = nullptr;
    cancelPendingUpdate();
    edit->state.removeListener (this);
    edit->getTransport().stop (false, true);
    masterMeterPlugin = nullptr;
    edit.reset();
}

void Project::initialiseTuneState()
{
    tuneState = edit->state.getOrCreateChildWithName (ids::TUNE, nullptr);
    initialisePatterns();
    initialisePlaylist();
    shownChannelGroup = tuneState[ids::shownGroup];
    tuneState.setProperty (ids::version, 3, nullptr);

    if (! tuneState.hasProperty (ids::songLoop))
        tuneState.setProperty (ids::songLoop, true, nullptr);
}

void Project::ensureMasterMeter()
{
    auto& masterList = edit->getMasterPluginList();

    for (auto* p : masterList)
        if (dynamic_cast<te::LevelMeterPlugin*> (p) != nullptr)
            masterMeterPlugin = p;

    if (masterMeterPlugin == nullptr)
        if ((masterMeterPlugin = edit->getPluginCache().createNewPlugin (te::LevelMeterPlugin::xmlTypeName, {})))
            masterList.insertPlugin (masterMeterPlugin, -1, nullptr);
}

//==============================================================================
juce::String Project::getName() const
{
    return file == juce::File() ? juce::String ("Untitled") : file.getFileNameWithoutExtension();
}

bool Project::hasUnsavedChanges() const
{
    return forceUnsaved || changeCounter != savedChangeCounter || edit->hasChangedSinceSaved();
}

bool Project::save()
{
    return file != juce::File() && writeTo (file);
}

bool Project::saveAs (const juce::File& f)
{
    return writeTo (f.withFileExtension (fileExtension));
}

bool Project::writeTo (const juce::File& target)
{
    // Let Tracktion finish any change notifications first, so nothing it does in response
    // lands after the save and marks the project edited again.
    edit->getUndoManager().dispatchPendingMessages();
    flushPluginState();
    storeCurrentPattern();
    auto xml = edit->state.createXml();

    if (xml == nullptr || ! target.getParentDirectory().createDirectory())
        return false;

    juce::TemporaryFile temp (target);

    if (! xml->writeTo (temp.getFile()) || ! temp.overwriteTargetFileWithTemporary())
        return false;

    file = target;
    forceUnsaved = false;
    savedChangeCounter = changeCounter;
    edit->resetChangedStatus();
    return true;
}

std::unique_ptr<juce::XmlElement> Project::createSnapshot()
{
    flushPluginState();
    storeCurrentPattern();
    return edit->state.createXml();
}

void Project::storeCurrentPattern()
{
    // Which pattern is current, and the play mode, are saved, but choosing them isn't an edit.
    const juce::ScopedValueSetter<bool> svs (ignoreTreeChanges, true);
    patternsState.setProperty (ids::current, getCurrentPattern(), nullptr);
    playlistState.setProperty (ids::playMode, playMode == PlayMode::song ? "song" : "pattern", nullptr);
    tuneState.setProperty (ids::shownGroup, getShownChannelGroup(), nullptr);
}

void Project::flushPluginState()
{
    // Writing plugin state into the tree is bookkeeping, not an edit.
    const juce::ScopedValueSetter<bool> svs (ignoreTreeChanges, true);
    edit->flushState();
}

//==============================================================================
void Project::beginUndoStep()   { edit->getUndoManager().beginNewTransaction(); }
bool Project::canUndo() const   { return edit->getUndoManager().canUndo(); }
bool Project::canRedo() const   { return edit->getUndoManager().canRedo(); }
void Project::undo()            { edit->undo(); refreshParametersFromState(); }
void Project::redo()            { edit->redo(); refreshParametersFromState(); }

void Project::refreshParametersFromState()
{
    // Undo and redo put parameter values back in the saved state, but Tracktion's parameters
    // don't re-read it (a property change might come from automation). Without this the
    // fader or knob moves back while the sound keeps the undone value.
    auto& um = edit->getUndoManager();
    um.beginNewTransaction();

    for (auto* plugin : te::getAllPlugins (*edit, true))
        for (auto* param : plugin->getAutomatableParameters())
            param->updateFromAttachedValue();

    // A value the undo took out of the state (never set before) reads back as its default, and
    // the parameter writes that default back explicitly, as a new undo action that would wipe
    // the redo history. Take it out again: the value is the same either way.
    if (um.getNumActionsInCurrentTransaction() > 0)
        um.undoCurrentTransactionOnly();
}

//==============================================================================
void Project::play()
{
    if (! canPlay())
        return;

    // Within the play range (in song mode, the time selection when there is one: it's the loop).
    auto& transport = edit->getTransport();
    const auto range = playMode == PlayMode::song && ! getTimeSelection().isEmpty() ? transport.getLoopRange()
                                                                                   : getPlayRange();

    if (! range.contains (transport.getPosition()))
        transport.setPosition (range.getStart());

    transport.play (false);

    if (playMode == PlayMode::song)
        songEndWatcher.startTimerHz (60);
}

void Project::stop()
{
    // Like FL Studio: stopping returns the playhead to the start of the pattern, or to
    // where song playback started.
    stopRecording();   // keeps the take (does nothing when not recording)
    auto& transport = edit->getTransport();
    transport.stop (false, false);
    songEndWatcher.stopTimer();
    returnToStart();
}

bool Project::canPlay() const
{
    // An empty song (no placements, audio or automation clips) has nothing to play.
    return playMode == PlayMode::pattern || getSongLengthBeats() > 0.0;
}

void Project::togglePlay()
{
    if (isPlaying()) stop();
    else             play();
}

bool Project::isPlaying() const
{
    return edit->getTransport().isPlaying();
}

double Project::getPositionSeconds() const
{
    const auto start = getPlayRange().getStart();
    return juce::jmax (0.0, (edit->getTransport().getPosition() - start).inSeconds());
}

void Project::returnToStart()
{
    edit->getTransport().setPosition (playMode == PlayMode::song ? edit->tempoSequence.toTime (te::BeatPosition::fromBeats (songStartBeat))
                                                                 : getPlayRange().getStart());
}

double Project::getBpm() const
{
    return edit->tempoSequence.getTempo (0)->getBpm();
}

void Project::setBpm (double bpm)
{
    bpm = juce::jlimit (te::TempoSetting::minBPM, te::TempoSetting::maxBPM, bpm);

    if (std::abs (bpm - getBpm()) > 1.0e-6)
        edit->tempoSequence.getTempo (0)->setBpm (bpm);
}

juce::String Project::getKey() const
{
    const auto k = music::parseKey (tuneState[ids::projectKey].toString());
    return k.has_value() ? music::keyName (*k) : juce::String();
}

void Project::setKey (const juce::String& key)
{
    const auto k = music::parseKey (key);
    const auto text = k.has_value() ? music::keyName (*k) : juce::String();

    if (text != getKey())
    {
        if (text.isEmpty())
            tuneState.removeProperty (ids::projectKey, &edit->getUndoManager());
        else
            tuneState.setProperty (ids::projectKey, text, &edit->getUndoManager());
    }
}

juce::String Project::detectKey() const
{
    std::array<double, 12> weights {};

    for (auto* channel : getChannels())
        for (auto pattern : getPatternIds())
            if (auto* clip = getPatternClip (*channel, pattern))
            {
                auto& notes = clip->getSequence().getNotes();

                if (notes.isEmpty())
                    continue;

                const auto pitch = notes.getFirst()->getNoteNumber();
                const bool drum = std::all_of (notes.begin(), notes.end(), [pitch] (auto* n) { return n->getNoteNumber() == pitch; });

                if (! drum)
                    for (auto* n : notes)
                        weights[(size_t) (n->getNoteNumber() % 12)] += n->getLengthBeats().inBeats();
            }

    const auto k = music::estimateKey (weights);
    return k.has_value() ? music::keyName (*k) : juce::String();
}

bool Project::isScaleLocked() const
{
    return tuneState[ids::scaleLock];
}

void Project::setScaleLocked (bool locked)
{
    if (locked != isScaleLocked())
    {
        if (locked)
            tuneState.setProperty (ids::scaleLock, true, &edit->getUndoManager());
        else
            tuneState.removeProperty (ids::scaleLock, &edit->getUndoManager());
    }
}

int Project::fitSamplerToKey (te::AudioTrack& track, const juce::String& sampleKey, bool oneShot)
{
    const auto from = music::parseKey (sampleKey);
    const auto to = music::parseKey (getKey());
    auto* sampler = dynamic_cast<SamplerPlugin*> (getInstrument (track));

    if (! from || ! to || sampler == nullptr)
        return 0;

    const auto shift = oneShot ? music::semitonesToTonic (*from, *to) : music::semitonesToKey (*from, *to);
    sampler->state.setProperty ("tune", (float) shift, &edit->getUndoManager());
    sampler->tuneParam->updateFromAttachedValue();
    return shift;
}

int Project::getTimeSigNumerator() const    { return edit->tempoSequence.getTimeSig (0)->numerator; }
int Project::getTimeSigDenominator() const  { return edit->tempoSequence.getTimeSig (0)->denominator; }

void Project::setTimeSignature (int numerator, int denominator)
{
    numerator = juce::jlimit (1, 32, numerator);

    if (! juce::isPowerOfTwo (denominator) || denominator < 1 || denominator > 32)
        denominator = 4;

    auto* ts = edit->tempoSequence.getTimeSig (0);

    if (ts->numerator != numerator || ts->denominator != denominator)
        ts->setStringTimeSig (juce::String (numerator) + "/" + juce::String (denominator));
}

bool Project::isLoopEnabled() const
{
    return tuneState.getProperty (ids::songLoop, true);
}

void Project::setLoopEnabled (bool shouldLoop)
{
    tuneState.setProperty (ids::songLoop, shouldLoop, nullptr);
    edit->getTransport().looping = playMode == PlayMode::pattern || shouldLoop;
}

bool Project::isMetronomeEnabled() const
{
    return edit->clickTrackEnabled.get();
}

void Project::setMetronomeEnabled (bool shouldBeOn)
{
    edit->clickTrackEnabled = shouldBeOn;
}

std::pair<int, double> Project::getBarAndBeat() const
{
    auto bb = edit->tempoSequence.toBarsAndBeats (edit->getTransport().getPosition());
    const auto startBar = playMode == PlayMode::song ? 0 : getPatternStartBar (getCurrentPattern());
    return { juce::jmax (0, bb.bars - startBar), bb.beats.inBeats() };
}

//==============================================================================
juce::Array<te::AudioTrack*> Project::getChannels() const
{
    juce::Array<te::AudioTrack*> channels;

    for (auto* t : te::getAudioTracks (*edit))
        if (! isInsert (*t) && ! isAudioTrack (*t) && ! isAutomationTrack (*t))
            channels.add (t);

    return channels;
}

te::Plugin::Ptr Project::createPlugin (const juce::PluginDescription& desc, juce::String& error)
{
    if (tuneEngine.getPluginCatalog().isDisabled (PluginCatalog::idOf (desc)))
    {
        error = desc.name + " is turned off in the Plugin Manager.";
        return {};
    }

    const auto type = te::PluginManager::isBuiltInPlugin (desc) ? desc.fileOrIdentifier
                                                                 : juce::String (te::ExternalPlugin::xmlTypeName);
    auto plugin = edit->getPluginCache().createNewPlugin (type, desc);

    if (plugin == nullptr)
    {
        error = "Couldn't create " + desc.name + ".";
        return {};
    }

    if (auto ext = dynamic_cast<te::ExternalPlugin*> (plugin.get()))
    {
        if (ext->getAudioPluginInstance() == nullptr && ! ext->isInitialisingAsync())
        {
            error = desc.name + " couldn't be loaded";
            auto reason = ext->getLoadError();
            error += reason.isNotEmpty() ? ": " + reason : juce::String (".");
            return {};
        }
    }

    return plugin;
}

te::AudioTrack* Project::addInstrumentChannel (const juce::PluginDescription& desc, juce::String& error)
{
    auto plugin = createPlugin (desc, error);

    if (plugin == nullptr)
        return nullptr;

    auto existing = getChannels();
    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);

    if (track == nullptr)
    {
        error = "This project can't hold any more channels.";
        return nullptr;
    }

    track->setName (uniqueChannelName (desc.name));
    setChannelGroup (*track, getShownChannelGroup());   // a channel added while a group is shown joins it (FL)
    track->setColour (channelColours[existing.size() % juce::numElementsInArray (channelColours)]);
    track->pluginList.insertPlugin (plugin, 0, nullptr);

    setSelectedChannel (track.get());
    return track.get();
}

te::AudioTrack* Project::addSamplerChannel (const juce::File& sample, juce::String& error)
{
    auto plugin = edit->getPluginCache().createNewPlugin (SamplerPlugin::xmlTypeName, {});
    auto* sampler = dynamic_cast<SamplerPlugin*> (plugin.get());

    if (sampler == nullptr)
    {
        error = "Couldn't create a sampler.";
        return nullptr;
    }

    if (! sampler->setSampleFile (sample, error))
        return nullptr;

    auto existing = getChannels();
    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);

    if (track == nullptr)
    {
        error = "This project can't hold any more channels.";
        return nullptr;
    }

    track->setName (uniqueChannelName (sample.getFileNameWithoutExtension()));
    setChannelGroup (*track, getShownChannelGroup());   // a channel added while a group is shown joins it (FL)
    track->setColour (channelColours[existing.size() % juce::numElementsInArray (channelColours)]);
    track->pluginList.insertPlugin (plugin, 0, nullptr);

    setSelectedChannel (track.get());
    return track.get();
}

bool Project::setChannelSample (te::AudioTrack& track, const juce::File& sample, juce::String& error)
{
    // A sampler channel just loads the file; any other channel swaps its instrument for a
    // sampler (effects, fader and notes stay), as dropping a sample on a channel does in FL.
    if (auto* sampler = dynamic_cast<SamplerPlugin*> (getInstrument (track)))
    {
        if (! sampler->setSampleFile (sample, error))
            return false;
    }
    else
    {
        auto plugin = edit->getPluginCache().createNewPlugin (SamplerPlugin::xmlTypeName, {});
        auto* newSampler = dynamic_cast<SamplerPlugin*> (plugin.get());

        if (newSampler == nullptr)
        {
            error = "Couldn't create a sampler.";
            return false;
        }

        if (! newSampler->setSampleFile (sample, error))
            return false;

        if (auto* old = getInstrument (track))
        {
            if (old->windowState != nullptr)
                old->windowState->closeWindowExplicitly(); // its window goes with it
            old->deleteFromParent();
        }

        track.pluginList.insertPlugin (plugin, 0, nullptr);
    }

    track.setName (uniqueChannelName (sample.getFileNameWithoutExtension()));
    return true;
}

juce::String Project::uniqueChannelName (const juce::String& base) const
{
    juce::StringArray names;
    for (auto* t : getChannels())
        names.add (t->getName());

    // "Piano 2" clones to "Piano 3", not "Piano 2 2".
    auto stem = base;
    if (auto last = base.fromLastOccurrenceOf (" ", false, false);
        last.isNotEmpty() && last.containsOnly ("0123456789") && base.contains (" "))
        stem = base.upToLastOccurrenceOf (" ", false, false);

    auto name = base;
    for (int n = 2; names.contains (name); ++n)
        name = stem + " " + juce::String (n);

    return name;
}

te::AudioTrack* Project::cloneChannel (te::AudioTrack& source)
{
    // The instrument's and effects' current state (presets, loaded samples) goes into the
    // copy, so it sounds the same. Notes stay with the original, as in FL Studio.
    source.flushStateToValueTree();
    auto state = source.state.createCopy();

    for (int i = state.getNumChildren(); --i >= 0;)
        if (te::Clip::isClipState (state.getChild (i)))
            state.removeChild (i, nullptr);

    te::EditItemID::remapIDs (state, nullptr, *edit);
    state.setProperty (te::IDs::name, uniqueChannelName (source.getName()), nullptr);

    auto track = edit->insertTrack (te::TrackInsertPoint (nullptr, &source), state, nullptr);
    auto* clone = dynamic_cast<te::AudioTrack*> (track.get());

    if (clone != nullptr)
        setSelectedChannel (clone);

    return clone;
}

void Project::removeChannel (te::AudioTrack& track)
{
    const bool wasSelected = track.itemID == selectedChannelID;
    edit->deleteTrack (&track);

    if (wasSelected)
    {
        auto channels = getChannels();
        setSelectedChannel (channels.isEmpty() ? nullptr : channels.getLast());
    }
}

void Project::renameChannel (te::AudioTrack& track, const juce::String& newName)
{
    auto trimmed = newName.trim();

    if (trimmed.isNotEmpty() && trimmed != track.getName())
        track.setName (trimmed);
}

void Project::setChannelColour (te::AudioTrack& track, juce::Colour c)
{
    // A channel's own insert (only this channel plays into it, and it wears the channel's
    // colour, as Route to New Insert makes it) keeps matching it.
    if (! isInsert (track))
        if (auto* insert = getChannelInsert (track))
            if (insert->getColour() == track.getColour() && getChannelsRoutedTo (*insert).size() == 1)
                insert->setColour (c);

    track.setColour (c);
}

bool Project::moveChannels (const juce::Array<te::AudioTrack*>& tracks, int delta)
{
    // Each selected channel swaps with the unselected one next to it, so a block of
    // selected channels moves together and one already at the edge stays put.
    auto channels = getChannels();
    bool moved = false;

    auto swapWith = [&] (int i, int j)
    {
        edit->moveTrack (channels[i], te::TrackInsertPoint (*channels[j], j < i));
        channels.swap (i, j);
        moved = true;
    };

    if (delta < 0)
    {
        for (int i = 1; i < channels.size(); ++i)
            if (tracks.contains (channels[i]) && ! tracks.contains (channels[i - 1]))
                swapWith (i, i - 1);
    }
    else if (delta > 0)
    {
        for (int i = channels.size() - 2; i >= 0; --i)
            if (tracks.contains (channels[i]) && ! tracks.contains (channels[i + 1]))
                swapWith (i, i + 1);
    }

    return moved;
}

void Project::moveChannelsTo (const juce::Array<te::AudioTrack*>& tracks, int insertIndex)
{
    const auto channels = getChannels();
    juce::Array<te::AudioTrack*> moving;

    for (auto* t : channels)
        if (tracks.contains (t))
            moving.add (t);

    // The first channel staying put at or after the insert point: the moved ones go before it.
    te::AudioTrack* anchor = nullptr;

    for (int i = juce::jmax (0, insertIndex); i < channels.size() && anchor == nullptr; ++i)
        if (! moving.contains (channels[i]))
            anchor = channels[i];

    if (anchor != nullptr)
    {
        for (auto* t : moving)
            edit->moveTrack (t, te::TrackInsertPoint (*anchor, true));
        return;
    }

    // At the end: after the last channel that stays.
    te::AudioTrack* last = nullptr;

    for (auto* t : channels)
        if (! moving.contains (t))
            last = t;

    if (last == nullptr)
        return;

    for (auto* t : moving)
    {
        edit->moveTrack (t, te::TrackInsertPoint (*last, false));
        last = t;
    }
}

//==============================================================================
juce::ValueTree Project::findChannelGroup (int group) const
{
    if (group <= 0)
        return {};

    return tuneState.getChildWithName (ids::GROUPS).getChildWithProperty (ids::id, group);
}

juce::Array<int> Project::getChannelGroups() const
{
    juce::Array<int> result;

    for (auto g : tuneState.getChildWithName (ids::GROUPS))
        if (g.hasType (ids::GROUP))
            result.add ((int) g[ids::id]);

    return result;
}

juce::String Project::getChannelGroupName (int group) const
{
    return findChannelGroup (group)[ids::name].toString();
}

int Project::addChannelGroup (const juce::String& name)
{
    auto* um = &edit->getUndoManager();
    auto groups = tuneState.getChildWithName (ids::GROUPS);

    if (! groups.isValid())
    {
        groups = juce::ValueTree (ids::GROUPS);
        groups.setProperty (ids::nextId, 1, nullptr);
        tuneState.appendChild (groups, um);
    }

    const int id = juce::jmax (1, (int) groups[ids::nextId]);
    groups.setProperty (ids::nextId, id + 1, um);

    juce::ValueTree g (ids::GROUP);
    g.setProperty (ids::id, id, nullptr);
    g.setProperty (ids::name, name.trim().isNotEmpty() ? name.trim() : "Group " + juce::String (groups.getNumChildren() + 1), nullptr);
    groups.appendChild (g, um);
    return id;
}

void Project::renameChannelGroup (int group, const juce::String& name)
{
    auto g = findChannelGroup (group);
    const auto trimmed = name.trim();

    if (g.isValid() && trimmed.isNotEmpty() && trimmed != g[ids::name].toString())
        g.setProperty (ids::name, trimmed, &edit->getUndoManager());
}

void Project::removeChannelGroup (int group)
{
    auto g = findChannelGroup (group);

    if (! g.isValid())
        return;

    auto* um = &edit->getUndoManager();

    for (auto* t : te::getAudioTracks (*edit))
        if (getChannelGroup (*t) == group)
            t->state.removeProperty (ids::tuneGroup, um);

    g.getParent().removeChild (g, um);

    if (shownChannelGroup == group)
        setShownChannelGroup (0);
}

int Project::getChannelGroup (const te::AudioTrack& t) const
{
    const int group = t.state[ids::tuneGroup];
    return findChannelGroup (group).isValid() ? group : 0;
}

void Project::setChannelGroup (te::AudioTrack& t, int group)
{
    if (group != 0 && ! findChannelGroup (group).isValid())
        return;

    if (group == 0)
        t.state.removeProperty (ids::tuneGroup, &edit->getUndoManager());
    else if ((int) t.state[ids::tuneGroup] != group)
        t.state.setProperty (ids::tuneGroup, group, &edit->getUndoManager());
}

int Project::getShownChannelGroup() const
{
    return findChannelGroup (shownChannelGroup).isValid() ? shownChannelGroup : 0;
}

void Project::setShownChannelGroup (int group)
{
    if (group != 0 && ! findChannelGroup (group).isValid())
        group = 0;

    if (group != shownChannelGroup)
    {
        shownChannelGroup = group;
        structureDirty = true;
        triggerAsyncUpdate();
    }
}

bool Project::isShownInRack (const te::AudioTrack& t) const
{
    const auto shown = getShownChannelGroup();
    return shown == 0 || getChannelGroup (t) == shown;
}

float Project::getChannelVolumeDb (te::AudioTrack& track) const
{
    auto* vp = track.getVolumePlugin();
    return vp != nullptr ? te::volumeFaderPositionToDB (vp->volume.get()) : 0.0f;
}

void Project::setChannelVolumeDb (te::AudioTrack& track, float db)
{
    // Written straight to the saved state (not through the automatable parameter, which
    // updates asynchronously) so the change lands in the current undo step.
    if (auto* vp = track.getVolumePlugin())
    {
        vp->volume = juce::jlimit (0.0f, 1.0f, te::decibelsToVolumeFaderPosition (db));
        vp->volParam->updateFromAttachedValue(); // the audio follows at once, not on the next message
    }
}

float Project::getChannelPan (te::AudioTrack& track) const
{
    auto* vp = track.getVolumePlugin();
    return vp != nullptr ? vp->pan.get() : 0.0f;
}

void Project::setChannelPan (te::AudioTrack& track, float pan)
{
    if (auto* vp = track.getVolumePlugin())
    {
        vp->pan = juce::jlimit (-1.0f, 1.0f, pan);
        vp->panParam->updateFromAttachedValue();
    }
}

te::Plugin* Project::getInstrument (te::AudioTrack& track) const
{
    for (auto* p : track.pluginList)
        if (p->isSynth())
            return p;

    return nullptr;
}

static bool isChannelInternalPlugin (te::Plugin& p)
{
    return dynamic_cast<te::VolumeAndPanPlugin*> (&p) != nullptr
        || dynamic_cast<te::LevelMeterPlugin*> (&p) != nullptr
        || dynamic_cast<te::AuxSendPlugin*> (&p) != nullptr
        || dynamic_cast<te::AuxReturnPlugin*> (&p) != nullptr
        || dynamic_cast<te::FreezePointPlugin*> (&p) != nullptr;   // added by freezing
}

juce::Array<te::Plugin*> Project::getEffects (te::PluginList& list) const
{
    juce::Array<te::Plugin*> result;

    for (auto* p : list)
        if (! p->isSynth() && ! isChannelInternalPlugin (*p))
            result.add (p);

    return result;
}

juce::Array<te::Plugin*> Project::getEffects (te::AudioTrack& track) const
{
    return getEffects (track.pluginList);
}

int Project::findFirstInternalPluginIndex (te::PluginList& list) const
{
    // Effects go before the fader and meter (and the sends after them), after any instrument
    // and aux return.
    int i = 0;

    for (auto* p : list)
    {
        if (dynamic_cast<te::VolumeAndPanPlugin*> (p) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (p) != nullptr
             || dynamic_cast<te::AuxSendPlugin*> (p) != nullptr || dynamic_cast<te::FreezePointPlugin*> (p) != nullptr)
            return i;

        ++i;
    }

    return -1;
}

te::Plugin* Project::addEffect (te::PluginList& list, const juce::PluginDescription& desc, juce::String& error)
{
    if (auto* owner = dynamic_cast<te::AudioTrack*> (list.getOwnerTrack()); owner != nullptr && isChannelFrozen (*owner))
    {
        error = owner->getName() + " is frozen. Unfreeze it to change its effects.";
        return nullptr;
    }

    if (getEffects (list).size() >= maxEffectSlots)
    {
        error = "Each mixer track holds up to " + juce::String (maxEffectSlots) + " effects.";
        return nullptr;
    }

    auto plugin = createPlugin (desc, error);

    if (plugin == nullptr)
        return nullptr;

    list.insertPlugin (plugin, findFirstInternalPluginIndex (list), nullptr);
    return plugin.get();
}

int Project::applyEffectChain (te::PluginList& list, const juce::File& chainFile, juce::String& error)
{
    const auto chain = chains::read (chainFile);

    if (chain.isEmpty())
    {
        error = "\"" + chainFile.getFileNameWithoutExtension() + "\" isn't an effect chain, or it is damaged.";
        return 0;
    }

    if (auto* owner = dynamic_cast<te::AudioTrack*> (list.getOwnerTrack()); owner != nullptr && isChannelFrozen (*owner))
    {
        error = owner->getName() + " is frozen. Unfreeze it to change its effects.";
        return 0;
    }

    const auto room = maxEffectSlots - getEffects (list).size();

    if (chain.size() > room)
    {
        error = "\"" + chainFile.getFileNameWithoutExtension() + "\" has " + juce::String (chain.size())
                  + " effects, and there is room for " + juce::String (juce::jmax (0, room)) + " more here.";
        return 0;
    }

    edit->getUndoManager().beginNewTransaction ("Add Effect Chain");
    int added = 0;

    for (auto state : chain)
    {
        te::EditItemID::remapIDs (state, nullptr, *edit);   // new IDs: the same chain can go on many lists

        if (list.insertPlugin (state, findFirstInternalPluginIndex (list)) != nullptr)
            ++added;
    }

    if (added == 0)
        error = "None of the effects in \"" + chainFile.getFileNameWithoutExtension() + "\" could be loaded.";

    return added;
}

te::Plugin* Project::addEffect (te::AudioTrack& track, const juce::PluginDescription& desc, juce::String& error)
{
    return addEffect (track.pluginList, desc, error);
}

void Project::removePlugin (te::Plugin& plugin)
{
    plugin.deleteFromParent();
}

void Project::moveEffect (te::PluginList& list, int fromIndex, int toIndex)
{
    auto effects = getEffects (list);

    if (! juce::isPositiveAndBelow (fromIndex, effects.size())
         || ! juce::isPositiveAndBelow (toIndex, effects.size())
         || fromIndex == toIndex)
        return;

    auto parent = effects[fromIndex]->state.getParent();
    parent.moveChild (parent.indexOf (effects[fromIndex]->state),
                      parent.indexOf (effects[toIndex]->state),
                      &edit->getUndoManager());
}

void Project::moveEffect (te::AudioTrack& track, int fromIndex, int toIndex)
{
    moveEffect (track.pluginList, fromIndex, toIndex);
}

te::AudioTrack* Project::getSelectedChannel() const
{
    for (auto* t : getChannels())
        if (t->itemID == selectedChannelID)
            return t;

    return nullptr;
}

void Project::setSelectedChannel (te::AudioTrack* track)
{
    auto newID = track != nullptr ? track->itemID : te::EditItemID();

    if (newID != selectedChannelID || mixerSelected || selectedAudioTrackID.isValid() || ! alsoSelectedChannels.isEmpty())
    {
        selectedChannelID = newID;
        alsoSelectedChannels.clear();
        mixerSelected = false;
        selectedAudioTrackID = {};
        selectionDirty = true;
        triggerAsyncUpdate();
    }
}

juce::Array<te::AudioTrack*> Project::getSelectedChannels() const
{
    juce::Array<te::AudioTrack*> result;

    for (auto* t : getChannels())
        if (isChannelSelected (*t))
            result.add (t);

    return result;
}

bool Project::isChannelSelected (const te::AudioTrack& t) const
{
    return t.itemID == selectedChannelID || alsoSelectedChannels.contains (t.itemID);
}

void Project::toggleChannelSelected (te::AudioTrack& track)
{
    if (! isChannelSelected (track))
    {
        // Added: it becomes the selected channel, the old one stays in the selection.
        const auto previous = selectedChannelID;
        auto others = alsoSelectedChannels;

        if (previous.isValid() && getSelectedChannel() != nullptr && ! others.contains (previous))
            others.add (previous);

        setSelectedChannel (&track);
        alsoSelectedChannels = others;
    }
    else if (! alsoSelectedChannels.isEmpty())
    {
        // Taken out; if it was the selected channel, another selected one takes its place.
        alsoSelectedChannels.removeFirstMatchingValue (track.itemID);

        if (track.itemID == selectedChannelID)
            selectedChannelID = alsoSelectedChannels.removeAndReturn (0);
    }

    selectionDirty = true;
    triggerAsyncUpdate();
}

void Project::makeSelectedChannelCurrent (te::AudioTrack& track)
{
    if (! alsoSelectedChannels.contains (track.itemID))
        return;

    alsoSelectedChannels.removeFirstMatchingValue (track.itemID);
    alsoSelectedChannels.add (selectedChannelID);
    selectedChannelID = track.itemID;
    selectionDirty = true;
    triggerAsyncUpdate();
}

void Project::selectChannelsTo (te::AudioTrack& track)
{
    const auto channels = getChannels();
    const int from = channels.indexOf (getSelectedChannel()), to = channels.indexOf (&track);

    if (from < 0 || to < 0)
    {
        setSelectedChannel (&track);
        return;
    }

    juce::Array<te::EditItemID> range;
    for (int i = juce::jmin (from, to); i <= juce::jmax (from, to); ++i)
        if (i != to)
            range.add (channels[i]->itemID);

    setSelectedChannel (&track);
    alsoSelectedChannels = range;
    selectionDirty = true;
    triggerAsyncUpdate();
}

te::LevelMeasurer* Project::getMasterMeter() const
{
    if (auto meter = dynamic_cast<te::LevelMeterPlugin*> (masterMeterPlugin.get()))
        return &meter->measurer;

    return nullptr;
}

//==============================================================================
static bool isInputRouting (juce::ValueTree t)
{
    for (; t.isValid(); t = t.getParent())
        if (t.hasType (te::IDs::INPUTDEVICES) || t.hasType (te::IDs::INPUTDEVICE) || t.hasType (te::IDs::INPUTDEVICEDESTINATION))
            return true;

    return false;
}

/// An audio clip (a wave clip in the playlist) or something inside one (its takes, say).
static bool isAudioClipData (juce::ValueTree t)
{
    for (; t.isValid() && ! t.hasType (te::IDs::TRACK); t = t.getParent())
        if (t.hasType (te::IDs::AUDIOCLIP))
            return true;

    return false;
}

/// Inside an automation channel (its clips, their curves, its points), not the track itself.
static bool isAutomationData (juce::ValueTree t)
{
    if (t.hasType (te::IDs::TRACK))
        return false;

    for (; t.isValid(); t = t.getParent())
        if (t.hasType (te::IDs::TRACK))
            return t.getProperty (ids::tuneAutomation, false);

    return false;
}

bool Project::shouldIgnore (const juce::ValueTree& tree) const
{
    return ignoreTreeChanges || isInputRouting (tree);
}

void Project::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    if (shouldIgnore (tree))
        return;

    if (tree.hasType (te::IDs::TRANSPORT))
        return; // play position, loop points etc. are not project edits

    // MidiClip::pitchTempoTrackChanged re-sends "mute" on every MIDI clip as a redraw nudge
    // (it fires after a project loads, too). Tune never mutes MIDI clips, so it's never an edit.
    if (tree.hasType (te::IDs::MIDICLIP) && property == te::IDs::mute)
        return;

    ++changeCounter;

    if (tree.hasType (te::IDs::TEMPO) || tree.hasType (te::IDs::TIMESIG))
    {
        // Pattern slots follow tempo and time signature. (Undo and redo only change the
        // stored values, so this is where the derived positions catch up.)
        syncTimeline();
        transportDirty = notesDirty = true;
    }
    else if (tree.hasType (ids::TUNE) || tree.hasType (te::IDs::CLICKTRACK))
    {
        transportDirty = true;
    }
    else if (tree.hasType (ids::PATTERN))
    {
        if (property == ids::bars)
        {
            syncTimeline();
            transportDirty = notesDirty = true;
        }

        patternsDirty = true;
    }
    else if (tree.hasType (ids::PATTERNS) || tree.hasType (ids::PLAYLIST))
    {
        return; // the next free id
    }
    else if (tree.hasType (ids::PLACEMENT))
    {
        syncTimeline();
        playlistDirty = transportDirty = true;
    }
    else if (tree.hasType (te::IDs::MIDICLIP) && property == ids::tunePlacement)
    {
        syncTimeline(); // a redo brings a placement's copy back before its placement id
    }
    else if (tree.hasType (te::IDs::MIDICLIP) && property == ids::tunePattern)
    {
        // A redo brings a pattern clip back before its pattern id.
        syncTimeline();
        notesDirty = true;
    }
    else if (isAutomationData (tree)
              || (tree.hasType (te::IDs::TRACK) && property == ids::tuneAutoLength))
    {
        // Automation clips are the song too (and their positions are derived).
        if (property == ids::tuneAutoStart || property == ids::tuneLane || property == ids::tuneAutoPattern
             || property == ids::tuneAutoLength || property == ids::tuneAutoClip)
            syncTimeline();

        playlistDirty = transportDirty = true;
    }
    else if (tree.hasType (te::IDs::NOTE))
    {
        notesDirty = true;
    }
    else if (isAudioClipData (tree))
    {
        // Audio clips are the song too: its length (and so the loop) can change.
        syncTimeline();
        playlistDirty = transportDirty = true;
    }
    else if (property == te::IDs::name || property == te::IDs::colour || property == te::IDs::mute
              || property == te::IDs::solo || property == te::IDs::enabled || property == ids::tuneGroup)
    {
        structureDirty = true;
    }
    else
    {
        return;
    }

    triggerAsyncUpdate();
}

static bool isNoteData (const juce::ValueTree& parent, const juce::ValueTree& child)
{
    return child.hasType (te::IDs::MIDICLIP) || parent.hasType (te::IDs::SEQUENCE)
        || child.hasType (te::IDs::NOTE) || child.hasType (te::IDs::SEQUENCE);
}

void Project::valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child)
{
    if (shouldIgnore (parent) || isInputRouting (child))
        return;

    ++changeCounter;

    if (parent.hasType (ids::PATTERNS))
    {
        syncTimeline();
        patternsDirty = notesDirty = transportDirty = true;
    }
    else if (parent.hasType (ids::PLAYLIST))
    {
        syncTimeline();
        playlistDirty = transportDirty = true;
    }
    else if (isAudioClipData (child) || isAudioClipData (parent) || isAutomationData (child) || isAutomationData (parent)
              || (parent.hasType (te::IDs::TRACK) && (bool) parent.getProperty (ids::tuneAutomation, false)))
    {
        syncTimeline();
        playlistDirty = transportDirty = true;
    }
    else if (isNoteData (parent, child))
    {
        // A redo can bring back a pattern clip positioned for an old tempo or layout.
        if (child.hasType (te::IDs::MIDICLIP))
            syncTimeline();

        notesDirty = true;
    }
    else
    {
        // Likewise a channel brought back by an undo, with its clips.
        if (child.hasType (te::IDs::TRACK))
        {
            syncTimeline();
            playlistDirty = transportDirty = true;   // its audio or automation clips
        }

        structureDirty = true;
    }

    triggerAsyncUpdate();
}

void Project::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int)
{
    if (shouldIgnore (parent) || isInputRouting (child))
        return;

    ++changeCounter;

    if (parent.hasType (ids::PATTERNS))
    {
        syncTimeline(); // the current pattern may be gone
        patternsDirty = notesDirty = transportDirty = true;
    }
    else if (parent.hasType (ids::PLAYLIST))
    {
        syncTimeline();
        playlistDirty = transportDirty = true;
    }
    else if (isAudioClipData (child) || isAudioClipData (parent) || isAutomationData (child) || isAutomationData (parent)
              || (parent.hasType (te::IDs::TRACK) && (bool) parent.getProperty (ids::tuneAutomation, false)))
    {
        syncTimeline();
        playlistDirty = transportDirty = true;
    }
    else
    {
        // A track going takes its audio clips (if any) out of the song.
        if (child.hasType (te::IDs::TRACK))
        {
            syncTimeline();
            playlistDirty = transportDirty = true;
        }

        (isNoteData (parent, child) ? notesDirty : structureDirty) = true;
    }

    triggerAsyncUpdate();
}

void Project::valueTreeChildOrderChanged (juce::ValueTree& parent, int oldIndex, int newIndex)
{
    if (shouldIgnore (parent))
        return;

    ++changeCounter;

    if (parent.hasType (ids::PATTERNS))
    {
        syncTimeline();
        patternsDirty = true;
        triggerAsyncUpdate();
        return;
    }

    // Tracktion re-sorts a track's clips by start time (asynchronously, after a move), which
    // shifts the plugins and other children around them too. Only a child passing another of
    // its own kind changes an order Tune shows (effects, channels); clips' order means nothing.
    const auto moved = parent.getChild (newIndex);

    if (te::Clip::isClipState (moved))
    {
        playlistDirty = true;
        triggerAsyncUpdate();
        return;
    }

    const int from = juce::jmin (oldIndex, newIndex), to = juce::jmax (oldIndex, newIndex);

    for (int i = from; i <= to; ++i)
    {
        if (i != newIndex && parent.getChild (i).getType() == moved.getType())
        {
            structureDirty = true;
            triggerAsyncUpdate();
            return;
        }
    }
}

void Project::handleAsyncUpdate()
{
    if (structureDirty && getSelectedChannel() == nullptr)
    {
        auto channels = getChannels();
        auto newID = channels.isEmpty() ? te::EditItemID() : channels.getLast()->itemID;

        if (newID != selectedChannelID)
        {
            selectedChannelID = newID;
            selectionDirty = true;
        }
    }

    if (std::exchange (structureDirty, false))
        listeners.call ([] (Listener& l) { l.projectStructureChanged(); });

    if (std::exchange (patternsDirty, false))
        listeners.call ([] (Listener& l) { l.projectPatternsChanged(); });

    if (std::exchange (playlistDirty, false))
        listeners.call ([] (Listener& l) { l.projectPlaylistChanged(); });

    if (std::exchange (transportDirty, false))
        listeners.call ([] (Listener& l) { l.projectTransportSettingsChanged(); });

    if (std::exchange (selectionDirty, false))
        listeners.call ([] (Listener& l) { l.projectSelectionChanged(); });

    if (std::exchange (notesDirty, false))
        listeners.call ([] (Listener& l) { l.projectNotesChanged(); });
}

} // namespace tune

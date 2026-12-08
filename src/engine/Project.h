#pragma once

#include "TracktionIncludes.h"

namespace tune
{
class TuneEngine;

/**
    One open project: a Tracktion Edit plus Tune's own settings stored inside it.

    The Edit's ValueTree is the single source of truth. Every user edit goes through the
    Edit's UndoManager, so undo/redo covers everything that is saved in the project
    (tempo, time signature, channels, plugins, plugin order, volume, pan, mute, solo, names,
    patterns and their notes). Transport state (play position, loop on/off, metronome on/off)
    and which pattern is current are not undoable, matching FL Studio.

    Message thread only.
*/
class Project  : private juce::ValueTree::Listener,
                 private juce::AsyncUpdater
{
public:
    static constexpr const char* fileExtension = ".tune";
    static constexpr int maxEffectSlots = 10;
    static constexpr int defaultPatternBars = 1;  // FL starts patterns at one bar
    static constexpr int maxPatternBars = 256;

    /// A new, empty, untitled project.
    static std::unique_ptr<Project> createNew (TuneEngine&);

    /// Loads a project file. Returns null and fills in error on failure.
    static std::unique_ptr<Project> load (TuneEngine&, const juce::File&, juce::String& error);

    /// Restores an autosave. The project keeps pointing at originalFile (which may be empty
    /// for a project that was never saved) and is marked as having unsaved changes.
    static std::unique_ptr<Project> loadRecovered (TuneEngine&, const juce::File& autosaveFile,
                                                   const juce::File& originalFile, juce::String& error);

    /// A new untitled project with a template's contents (Templates.h), under a new ID so it
    /// shares no caches with others made from the same template. Not marked as edited.
    static std::unique_ptr<Project> createFromTemplate (TuneEngine&, const juce::File& templateFile, juce::String& error);

    ~Project() override;

    te::Edit& getEdit() noexcept               { return *edit; }
    TuneEngine& getEngine() noexcept            { return tuneEngine; }

    //==============================================================================
    juce::File getFile() const                  { return file; }
    juce::String getName() const;
    bool hasUnsavedChanges() const;

    /// Saves to the current file. Returns false if there is no file yet or writing failed.
    bool save();
    bool saveAs (const juce::File&);

    /// Serialises the project for an autosave. Cheap enough to call on the message thread;
    /// the caller writes the result to disk on a background thread.
    std::unique_ptr<juce::XmlElement> createSnapshot();

    /// Increments on every change to the project, including ones that are undone.
    juce::uint64 getChangeCounter() const noexcept  { return changeCounter; }

    //==============================================================================
    /// Starts a new undo step. Call once at the start of every user action
    /// (a click, or the start of a drag) so the whole action undoes in one go.
    void beginUndoStep();
    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();
    /// Undo and redo call this: parameters take their values from the saved state again.
    void refreshParametersFromState();

    //==============================================================================
    /// False in song mode with an empty playlist: there is nothing to play.
    bool canPlay() const;
    void play();
    void stop();
    void togglePlay();
    bool isPlaying() const;
    /// The play position in seconds from the start of the current pattern.
    double getPositionSeconds() const;
    void returnToStart();

    double getBpm() const;
    void setBpm (double);

    /// The project's key as music::keyName writes it ("Am", "F#"), or empty for none. Undoable.
    juce::String getKey() const;
    void setKey (const juce::String&);
    /// The key the notes suggest: every pattern's notes on melodic channels (a channel whose
    /// notes all share one pitch is a drum and doesn't count), weighted by length. Empty when
    /// there's nothing to go on.
    juce::String detectKey() const;
    /// Key lock (TUNE/scaleLock, undoable): with a key set, the piano roll keeps notes in its
    /// scale and samples dropped on a sampler are pitched into the key.
    bool isScaleLocked() const;
    void setScaleLocked (bool);
    /// Pitches a sampler channel into the project key (its Pitch knob, undoable): a loop or
    /// chord the short way to the key (relative keys match), a one-shot onto the tonic. Returns
    /// the shift, 0 when there is nothing to do (no key, no sampler, no sample key).
    int fitSamplerToKey (te::AudioTrack&, const juce::String& sampleKey, bool oneShot);
    int getTimeSigNumerator() const;
    int getTimeSigDenominator() const;
    void setTimeSignature (int numerator, int denominator);

    /// Song-mode looping (arrives with the playlist). Patterns always loop, as in FL
    /// Studio's pattern mode. Saved with the project; not undoable.
    bool isLoopEnabled() const;
    void setLoopEnabled (bool);

    bool isMetronomeEnabled() const;
    void setMetronomeEnabled (bool);

    /// The current bar (0-based) and beats into that bar for the play position, counted
    /// from the start of the current pattern.
    std::pair<int, double> getBarAndBeat() const;

    //==============================================================================
    /// Channels are Tracktion audio tracks holding an instrument plugin in the first slot,
    /// then up to maxEffectSlots effects, then Tracktion's volume/pan and meter plugins.
    juce::Array<te::AudioTrack*> getChannels() const;

    /// Adds a channel playing the given instrument. Returns null and sets error on failure.
    te::AudioTrack* addInstrumentChannel (const juce::PluginDescription&, juce::String& error);
    /// Copies a channel (instrument with its current state, effects, fader, pan, colour) to
    /// just below it and selects the copy. Notes aren't copied. Null if the project is full.
    te::AudioTrack* cloneChannel (te::AudioTrack&);
    /// Adds a channel playing an audio file in Tune's sampler, named after the file.
    te::AudioTrack* addSamplerChannel (const juce::File&, juce::String& error);
    /// Makes a channel play an audio file: a sampler channel loads it, any other channel
    /// swaps its instrument for a sampler (keeping its effects and notes). Undoable.
    bool setChannelSample (te::AudioTrack&, const juce::File&, juce::String& error);
    void removeChannel (te::AudioTrack&);
    void renameChannel (te::AudioTrack&, const juce::String&);
    void setChannelColour (te::AudioTrack&, juce::Colour);
    /// Moves channels one place up (delta -1) or down (+1) in the rack, each past the next
    /// unselected channel (FL's Alt+Up/Down). False if none could move. Undoable.
    bool moveChannels (const juce::Array<te::AudioTrack*>&, int delta);
    /// Moves channels (keeping their order) to just before the channel at insertIndex in
    /// getChannels(), or to the end for getChannels().size(). Undoable.
    void moveChannelsTo (const juce::Array<te::AudioTrack*>&, int insertIndex);

    /** Channel groups (FL's filter groups): named groups a channel (or audio track) can
        belong to, one each; the rack shows all channels or one group. Groups and membership
        are undoable and saved; which group is shown is saved but isn't an edit. */
    juce::Array<int> getChannelGroups() const;
    juce::String getChannelGroupName (int group) const;
    /// Adds a group ("Group N" for an empty name); returns its id.
    int addChannelGroup (const juce::String& name);
    void renameChannelGroup (int group, const juce::String& name);
    /// Removes a group; its channels stay, in no group. Shows all channels if it was shown.
    void removeChannelGroup (int group);
    /// A track's group, 0 for none.
    int getChannelGroup (const te::AudioTrack&) const;
    void setChannelGroup (te::AudioTrack&, int groupOrZero);
    /// The group the rack shows, 0 for all channels.
    int getShownChannelGroup() const;
    void setShownChannelGroup (int groupOrZero);
    /// Whether the rack shows this track with the current group.
    bool isShownInRack (const te::AudioTrack&) const;
    /// The colours new channels and patterns cycle through (also offered in colour menus).
    static juce::Array<juce::Colour> getChannelPalette();

    /// Channel fader in dB (Tracktion's fader law, -inf..+6 dB) and pan -1..1. Undoable.
    float getChannelVolumeDb (te::AudioTrack&) const;
    void setChannelVolumeDb (te::AudioTrack&, float db);
    float getChannelPan (te::AudioTrack&) const;
    void setChannelPan (te::AudioTrack&, float pan);

    /// Mute and solo are performance controls: like FL Studio they are saved but not undoable.

    te::Plugin* getInstrument (te::AudioTrack&) const;
    juce::Array<te::Plugin*> getEffects (te::AudioTrack&) const;

    /// Appends an effect after the channel's existing effects.
    te::Plugin* addEffect (te::AudioTrack&, const juce::PluginDescription&, juce::String& error);
    void removePlugin (te::Plugin&);
    void moveEffect (te::AudioTrack&, int fromIndex, int toIndex);

    /// The same for any plugin list: a channel's or insert's, or the master's.
    juce::Array<te::Plugin*> getEffects (te::PluginList&) const;
    te::Plugin* addEffect (te::PluginList&, const juce::PluginDescription&, juce::String& error);
    void moveEffect (te::PluginList&, int fromIndex, int toIndex);

    /// Appends an effect chain preset (EffectChains.h) after the list's effects, each with its
    /// saved settings, as one undo step. Refuses (nothing added) when the list is frozen or the
    /// chain doesn't fit in maxEffectSlots. Returns the number of effects added.
    int applyEffectChain (te::PluginList&, const juce::File& chainFile, juce::String& error);

    //==============================================================================
    /** The mixer (FL Studio's): the master and up to maxInserts inserts.

        An insert is an audio track marked tuneInsert, never listed as a channel. A channel
        plays into the master (the default) or into one insert (its track's output goes to
        the insert's track). Inserts play into the master. An insert can also send to other
        inserts (post-fader aux sends; the receiving insert has an aux return on its own bus).
        Insert effects, fader, pan, mute and solo use the same calls as channels.
    */
    static constexpr int maxInserts = 32;

    static bool isInsert (const te::Track&);
    juce::Array<te::AudioTrack*> getInserts() const;
    /// Adds an insert ("Insert N") after the others. Null (and error) when the mixer is full.
    te::AudioTrack* addInsert (juce::String& error);
    /// Removes an insert: channels playing into it go to the master, sends to it go.
    void removeInsert (te::AudioTrack&);

    /// The insert a channel plays into, or null for the master.
    te::AudioTrack* getChannelInsert (te::AudioTrack& channel) const;
    void setChannelInsert (te::AudioTrack& channel, te::AudioTrack* insertOrNullForMaster);
    juce::Array<te::AudioTrack*> getChannelsRoutedTo (te::AudioTrack& insert) const;
    /** FL's "route to free mixer tracks": gives each channel an insert of its own, named and
        coloured after it. Free inserts (nothing routed in, no effects) are used first, in
        order, then new ones are added. A channel already alone on an insert keeps it.
        Returns how many channels were routed; error says if the mixer ran out. */
    int routeChannelsToOwnInserts (const juce::Array<te::AudioTrack*>&, juce::String& error);
    /// The insert last picked in the mixer (null for the master), even after a channel has
    /// been selected since: what Route Selected Channels routes to (FL's Ctrl+L).
    te::AudioTrack* getMixerCursor() const;

    /// Sends between inserts. A send can't go to itself or make a loop.
    bool canSend (te::AudioTrack& from, te::AudioTrack& to) const;
    juce::Array<te::AudioTrack*> getSendTargets (te::AudioTrack& from) const;
    void addSend (te::AudioTrack& from, te::AudioTrack& to);
    void removeSend (te::AudioTrack& from, te::AudioTrack& to);
    /// The send's level in dB (fader law, -inf..+6), or -100 if there's no send.
    float getSendLevelDb (te::AudioTrack& from, te::AudioTrack& to) const;
    void setSendLevelDb (te::AudioTrack& from, te::AudioTrack& to, float db);

    /// Freezing renders a channel (instrument and effects) to audio that plays instead, freeing
    /// the CPU its plugins used. Its fader, pan, routing and sends stay live; note and effect
    /// changes aren't heard until it's unfrozen. Not undoable (Tracktion's freeze).
    bool isChannelFrozen (te::AudioTrack&) const;
    bool freezeChannel (te::AudioTrack&, juce::String& error);
    void unfreezeChannel (te::AudioTrack&);

    /// Renders the channel's notes in the current pattern, as they sound now (effects, fader,
    /// pan; not its insert), to a WAV in folder and adds a sampler channel playing it, routed
    /// like the original, which is muted. Undoable (the file stays). Null with an error if the
    /// channel has no notes there or the render fails.
    te::AudioTrack* bounceChannel (te::AudioTrack&, const juce::File& folder, juce::String& error);

    float getMasterVolumeDb() const;
    void setMasterVolumeDb (float);
    float getMasterPan() const;
    void setMasterPan (float);

    /// The channel that live MIDI (computer keyboard, controllers) plays. Not undoable.
    te::AudioTrack* getSelectedChannel() const;
    void setSelectedChannel (te::AudioTrack*);
    /// The channels selected in the rack (the selected channel and any added with Ctrl/Cmd- or
    /// Shift-click), in rack order. Commands that act on channels (fill steps, routing) use
    /// these. Selecting one channel with setSelectedChannel ends the others. Not undoable.
    juce::Array<te::AudioTrack*> getSelectedChannels() const;
    bool isChannelSelected (const te::AudioTrack&) const;
    /// Ctrl/Cmd-click: adds the channel to the selection (and makes it the selected channel),
    /// or takes it out (unless it's the only one).
    void toggleChannelSelected (te::AudioTrack&);
    /// Shift-click: selects every channel from the selected one to this one.
    void selectChannelsTo (te::AudioTrack&);
    /// Makes a channel in the selection the selected channel, keeping the selection.
    void makeSelectedChannelCurrent (te::AudioTrack&);

    /// What the inspector shows: the selected channel, or a mixer track picked in the mixer
    /// (an insert or the master), or an audio track picked in the channel rack. Selecting
    /// one ends the others. Not undoable.
    bool isMixerTrackSelected() const;
    /// The audio track picked in the rack (its effects show in the inspector), or null.
    te::AudioTrack* getSelectedAudioTrack() const;
    void setSelectedAudioTrack (te::AudioTrack*);
    /// The selected insert, or null for the master (or when no mixer track is selected).
    te::AudioTrack* getSelectedMixerTrack() const;
    void setSelectedMixerTrack (te::AudioTrack* insertOrNullForMaster);
    /// The effect chain the inspector edits: the selected mixer track's, else the selected
    /// channel's. Null when there is neither.
    te::PluginList* getSelectedEffectList() const;
    juce::String getSelectedEffectListName() const;
    /// A mixer track's plugin list (the master's for null).
    te::PluginList& getMixerPluginList (te::AudioTrack* insertOrNullForMaster) const;

    //==============================================================================
    /** Patterns, as in FL Studio. A pattern holds notes for any of the channels; the
        channel rack and the piano roll edit the current pattern, and playing loops it.

        Patterns are listed in the PATTERNS tree inside the project (id, name, colour,
        length in bars). A channel's notes for a pattern live in a MIDI clip on its track,
        made on first use and marked with the pattern's id. Each pattern has its own stretch
        of the timeline (its slot), laid out one after another, so switching patterns only
        moves the loop. Slot positions follow tempo, time signature and pattern lengths:
        they are derived, kept in step by syncTimeline() and never go through the undo manager.
    */
    juce::Array<int> getPatternIds() const;          // in list order
    int getNumPatterns() const;
    /// The pattern being edited and played; always a valid id.
    int getCurrentPattern() const;
    void setCurrentPattern (int id);
    /// Selects the pattern delta places up or down the list (wrapping).
    void selectAdjacentPattern (int delta);

    juce::String getPatternName (int id) const;
    void renamePattern (int id, const juce::String&);
    juce::Colour getPatternColour (int id) const;
    void setPatternColour (int id, juce::Colour);
    int getPatternBars (int id) const;
    void setPatternBars (int id, int bars);

    /// Adds an empty pattern at the end of the list and makes it current. Returns its id.
    int addPattern();
    /// Copies a pattern (notes, length, colour) to just after it and makes the copy current.
    int clonePattern (int id);
    /// The last pattern can't be deleted.
    bool canDeletePattern() const               { return getNumPatterns() > 1; }
    void deletePattern (int id);

    /// The current pattern's length (the transport's pattern-length field).
    int getLoopBars() const                     { return getPatternBars (getCurrentPattern()); }
    void setLoopBars (int bars)                 { setPatternBars (getCurrentPattern(), bars); }

    static constexpr int defaultStepNote = 60;   // C5 in FL naming
    static constexpr int defaultStepVelocity = 100;

    /// Sixteenth notes per bar for the current time signature (16 in 4/4, 12 in 6/8, 12 in 3/4).
    int getStepsPerBar() const;
    /// Sixteenth notes per beat (4 in 4/4, 2 in 6/8).
    int getStepsPerBeat() const;
    int getPatternSteps() const                 { return getStepsPerBar() * getLoopBars(); }
    te::BeatDuration getStepLength() const;
    double getBeatsPerBar() const;
    /// The current pattern's length in beats.
    double getPatternLengthBeats() const        { return getBeatsPerBar() * getLoopBars(); }

    /// The channel's clip for a pattern (the current one by default), or null if it has none.
    te::MidiClip* getPatternClip (te::AudioTrack&, int patternId) const;
    te::MidiClip* getPatternClip (te::AudioTrack& t) const { return getPatternClip (t, getCurrentPattern()); }

    /// A step is on when a note starts exactly on it.
    bool isStepOn (te::AudioTrack&, int step) const;
    /// Turns a step on (adds a step-long note at defaultStepNote) or off (removes the notes
    /// starting on it). Undoable; begin an undo step first.
    void setStep (te::AudioTrack&, int step, bool on);
    /// FL's Fill each N steps: the channel's notes in the current pattern become a step every
    /// `every` steps from the first (replacing what was there); 0 clears them (Clear steps).
    /// Undoable; begin an undo step first.
    void fillSteps (te::AudioTrack&, int every);

    /// Edits a channel's notes in the current pattern: makes its clip if needed, then calls fn
    /// with the notes (in beats from the pattern start) and the undo manager to pass to every
    /// change. Lengthens the pattern to fit notes that end past it. Begin an undo step first.
    void editPatternNotes (te::AudioTrack&, const std::function<void (te::MidiList&, juce::UndoManager&)>& fn);

    /// Beats into the current pattern at the play position, or -1 when stopped.
    double getPatternPlayBeat() const;
    /// The step under the play position, or -1 when stopped.
    int getPlayingStep() const;

    /// A pattern's stretch of the timeline (the loop while it's current).
    te::TimeRange getPatternTimeRange (int id) const;

    //==============================================================================
    /** The playlist (FL Studio's): patterns placed on lanes along the song timeline.

        Placements are listed in the PLAYLIST tree (id, pattern, lane, start and length in
        beats); a placement longer than its pattern repeats it. For playback each placement
        gets a copy of its pattern's clip on every channel that has notes in that pattern,
        marked with the placement's id. The copies are made, refilled and removed by the
        same undoable actions that change placements or notes; their positions are derived
        (syncTimeline). The song runs from 0 to the end of the last placement, and the
        pattern slots come after it.

        In pattern mode, play loops the current pattern; in song mode it plays the playlist,
        looping if isLoopEnabled(), otherwise stopping at the end. The mode is saved with
        the project but switching it isn't an edit.
    */
    enum class PlayMode { pattern, song };
    PlayMode getPlayMode() const noexcept       { return playMode; }
    void setPlayMode (PlayMode);

    struct Placement
    {
        int id = 0, pattern = 0, lane = 0;
        double start = 0.0, length = 0.0;   // beats
    };

    static constexpr int maxLanes = 100;

    juce::Array<Placement> getPlacements() const;
    Placement getPlacement (int id) const;
    /// Places a pattern, as long as the pattern. Returns the new placement's id.
    int addPlacement (int pattern, int lane, double startBeats);
    void movePlacement (int id, int lane, double startBeats);
    void setPlacementLength (int id, double lengthBeats);
    void removePlacement (int id);

    /// The end of the last placement (0 for an empty playlist).
    double getSongLengthBeats() const;
    /// The song's stretch of the timeline (at least a bar).
    te::TimeRange getSongTimeRange() const;
    /// Beats from the start of the song at the play position in song mode, otherwise -1.
    double getSongPlayBeat() const;
    /// Switches to song mode and moves the play position to beats from the start of the song
    /// (where play starts from, and stop returns to, from then on).
    void setSongPosition (double beats);

    /// The clips that make up the song, or one pattern, for rendering.
    juce::Array<te::Clip*> getSongClips() const;
    juce::Array<te::Clip*> getPatternClips (int patternId) const;

    //==============================================================================
    /** Audio in the playlist: recorded or imported audio files, as Tracktion wave clips.

        They live on audio tracks (Tracktion audio tracks marked tuneAudio: not channels,
        not inserts), one per source, each with a fader, pan and mixer routing like a
        channel. A clip's lane in the playlist is a property of the clip; its position is
        in song time, so audio plays in song mode only (pattern slots come after the song).
        Every change goes through the undo manager.
    */
    static bool isAudioTrack (const te::Track&);
    juce::Array<te::AudioTrack*> getAudioTracks() const;
    /// An empty audio track (to record into). Null if the project is full.
    te::AudioTrack* addAudioTrack (const juce::String& name, juce::String& error);

    juce::Array<te::WaveAudioClip*> getAudioClips() const;
    static int getAudioClipLane (const te::Clip&);
    /// Places an audio file on a lane, as long as the file (at the project tempo if it's a
    /// loop with tempo metadata). Goes on onto, or on a new audio track named after the file.
    te::WaveAudioClip* addAudioClip (const juce::File&, int lane, double startBeats, juce::String& error,
                                     te::AudioTrack* onto = nullptr);
    void moveAudioClip (te::WaveAudioClip&, int lane, double startBeats);
    /// Trims either edge: the audio stays where it is in time, only the part heard changes.
    void trimAudioClip (te::WaveAudioClip&, double startBeats, double endBeats);
    void removeAudioClip (te::WaveAudioClip&);
    te::WaveAudioClip* duplicateAudioClip (te::WaveAudioClip&, int lane, double startBeats);

    void setAudioClipGainDb (te::WaveAudioClip&, float db);
    /// Fade lengths in beats (clamped so they don't overlap).
    void setAudioClipFades (te::WaveAudioClip&, double fadeInBeats, double fadeOutBeats);
    void setAudioClipReversed (te::WaveAudioClip&, bool);
    /// Pitch in semitones, -24..24 (keeps the length).
    void setAudioClipPitch (te::WaveAudioClip&, float semitones);
    /// Follow the project tempo (stretching), for loops.
    void setAudioClipFollowsTempo (te::WaveAudioClip&, bool);
    static bool audioClipFollowsTempo (const te::WaveAudioClip&);

    /// The slicer: splits a clip at the given song beats (the pieces keep their audio where
    /// it was). Returns the pieces, left to right.
    juce::Array<te::WaveAudioClip*> sliceAudioClip (te::WaveAudioClip&, juce::Array<double> atBeats);
    /// Chops a clip into a new sampler channel (FL's slicer): a slice at each of the given song
    /// beats inside the clip, played by the keys from the sampler's root key (C5) up, and a
    /// note per slice in the current pattern where it played. Null and an error if it fails.
    te::AudioTrack* sliceAudioClipToSampler (te::WaveAudioClip&, juce::Array<double> atBeats, juce::String& error);
    /// Where a clip's audio has hits (onsets), in song beats, inside the clip.
    juce::Array<double> findTransients (te::WaveAudioClip&, float sensitivity = 0.5f) const;
    /// Where the beats (or steps of stepBeats) fall inside a clip, in song beats.
    juce::Array<double> getGridSlicePoints (te::WaveAudioClip&, double stepBeats) const;

    //==============================================================================
    /** Automation clips (FL Studio's). An automation channel moves one parameter of a plugin
        (a channel's or an insert's fader and pan, the master's, any effect or instrument
        knob). It is an audio track marked tuneAutomation, listed in the rack after the audio
        tracks, holding:
          - one curve: points in beats from its start (values 0..1 of the parameter's range,
            through its skew, and a bend -1..1 per point), in a TUNEPOINTS child of the track,
            and a length in beats (tuneAutoLength);
          - its clips in the playlist (lane, start in beats; all as long as the curve), where it
            plays in song mode;
          - a copy at the start of every pattern's slot, cut to the pattern's length, so the
            automation plays in pattern mode too, from the start of whichever pattern loops.
        Each clip carries a Tracktion curve modifier (AutomationCurveList) aimed at the
        parameter; Tune writes the points into every one of them. Outside its clips the
        parameter is where its knob is. Every change goes through the undo manager; clip
        positions are derived from Tune's properties in syncTimeline.
    */
    static bool isAutomationTrack (const te::Track&);
    juce::Array<te::AudioTrack*> getAutomationTracks() const;
    /// The parameter an automation channel moves, or null if its plugin has gone.
    te::AutomatableParameter* getAutomationParameter (const te::AudioTrack&) const;
    /// A plugin's parameter by the plugin's ID (the master volume plugin included), or null.
    te::AutomatableParameter* findParameter (te::EditItemID plugin, const juce::String& paramID) const;
    /// "Surge XT 3 Volume": the parameter's owner (channel, insert, master, plugin) and name.
    juce::String describeParameter (const te::AutomatableParameter&) const;

    /// Makes an automation channel for a parameter, its curve flat at the parameter's
    /// current value for a bar, with a clip on the lane at startBeats. Undoable; begin an
    /// undo step first. Null with an error if the project is full.
    te::AudioTrack* createAutomation (te::AutomatableParameter&, int lane, double startBeats, juce::String& error);

    struct AutomationPoint
    {
        double beat = 0.0;      // from the curve's start
        float value = 0.0f;     // 0..1 of the parameter's range
        float curve = 0.0f;     // bend towards the next point, -1..1 (0 is a straight line)
        bool operator== (const AutomationPoint&) const = default;
    };

    juce::Array<AutomationPoint> getAutomationPoints (const te::AudioTrack&) const;
    /// Replaces the curve's points (sorted by beat, kept inside the length). Undoable.
    void setAutomationPoints (te::AudioTrack&, juce::Array<AutomationPoint>);
    double getAutomationLength (const te::AudioTrack&) const;
    /// At least a step; points past the new end are dropped. Undoable.
    void setAutomationLength (te::AudioTrack&, double beats);
    /// The curve's value (0..1) at a beat from its start, as it plays.
    float getAutomationValueAt (const te::AudioTrack&, double beat) const;
    /// numValues of the curve (0..1), evenly spaced from fromBeat to toBeat: for drawing it.
    juce::Array<float> getAutomationShape (const te::AudioTrack&, double fromBeat, double toBeat, int numValues) const;
    /// A muted automation channel's clips carry no curve, so the control stays where its
    /// knob is. Undoable (mute and curves together).
    void setAutomationMuted (te::AudioTrack&, bool muted);

    /// The automation clips in the playlist (every automation channel's).
    juce::Array<te::MidiClip*> getAutomationClips() const;
    static bool isAutomationClip (const te::Clip&);
    double getAutomationClipStart (const te::Clip&) const;   // song beats
    te::MidiClip* addAutomationClip (te::AudioTrack&, int lane, double startBeats);
    void moveAutomationClip (te::Clip&, int lane, double startBeats);
    void removeAutomationClip (te::Clip&);
    /// The first lane with nothing on it at all (placements, audio or automation clips).
    int getFirstEmptyLane() const;

    //==============================================================================
    /** MIDI controller links (FL's "Link to controller"): a knob or fader on a MIDI controller
        moves a parameter. Link: start linking a parameter, then the next controller (CC) moved
        is linked to it. Project links live in the project (TUNE/LINKS, undoable); links for all
        projects live in the app settings (tune.controllerLinks) and name a role instead of a
        plugin: the master's volume or pan, or the selected channel's volume, pan or an
        instrument parameter, so one knob follows the channel you select.
    */
    struct ControllerLink
    {
        int channel = 1, controller = 0;    // MIDI channel 1-16, CC number
        bool allProjects = false;
    };

    void startLinkingController (te::AutomatableParameter&, bool allProjects);
    void cancelLinkingController();
    /// The parameter waiting for a controller to move, or null.
    te::AutomatableParameter* getParameterBeingLinked() const;
    /// Whether a parameter has a role that every project has (see above).
    bool canLinkForAllProjects (te::AutomatableParameter&) const;
    /// The parameter's link (project links first), if it has one.
    std::optional<ControllerLink> getControllerLink (te::AutomatableParameter&) const;
    void unlinkController (te::AutomatableParameter&);
    /// Called (through Tracktion's controller mappings) with every controller move: links a
    /// parameter being linked, or moves the linked ones. Value 0..1, channel 1-16.
    bool handleControllerMove (int controller, float value, int channel);
    /// Told when a link is made ("Surge XT Cutoff is linked to CC 74").
    std::function<void (const juce::String&)> onControllerLinked;

    //==============================================================================
    /** Recording into audio tracks. Arm a track, then record: the transport plays the song
        from the play position and the audio input lands as a clip on the armed track's lane
        (lane 0 unless set). With punch on, only the time selection is recorded (straight
        through, not looping: Tracktion can't do both). Otherwise, with the song loop on and a
        loop of 2 seconds or more (the time selection, or the whole song), each pass is kept
        as a take of one clip (pick one with setAudioClipTake). Monitoring plays the input
        through the armed track while armed.
    */
    te::AudioTrack* getArmedTrack() const;
    void setArmedTrack (te::AudioTrack*);   // null disarms
    int getRecordLane() const noexcept              { return recordLane; }
    void setRecordLane (int lane)                   { recordLane = juce::jlimit (0, maxLanes - 1, lane); }

    bool isMonitoringInput() const noexcept         { return monitorInput; }
    void setMonitoringInput (bool);
    bool isPunchEnabled() const;
    void setPunchEnabled (bool);
    /// The playlist's time selection in song beats (saved, not undoable, like the song loop):
    /// song mode loops over it, and punch records inside it. Empty when there is none.
    juce::Range<double> getTimeSelection() const;
    void setTimeSelection (juce::Range<double> beats);

    /// The wave input that records (the device's first input pair), or null with no input.
    te::WaveInputDevice* getRecordingInput() const;
    bool startRecording (juce::String& error);
    bool isRecording() const;
    /// Stops recording (and playback); the new clip is selectable at once.
    void stopRecording();

    int getAudioClipTakeCount (te::WaveAudioClip&) const;
    int getAudioClipTake (te::WaveAudioClip&) const;
    void setAudioClipTake (te::WaveAudioClip&, int take);

    //==============================================================================
    /** Recording notes (FL's record into the pattern): what's played on the typing keyboard or
        a MIDI controller goes into the selected channel's current pattern while it loops
        (pattern mode: recording switches to it, from the pattern's start). Tracktion folds the
        loop passes into the pattern's clip; then overdub keeps the old notes and replace takes
        them away (only if something was played), and quantize-on-record moves the new notes'
        starts to the nearest step. A count-in of 0-2 bars clicks first. The options are app
        settings (tune.record.*), the take one undo step.
    */
    enum class MidiRecordMode { overdub, replace };
    MidiRecordMode getMidiRecordMode() const;
    void setMidiRecordMode (MidiRecordMode);
    bool isQuantizeOnRecord() const;
    void setQuantizeOnRecord (bool);
    int getCountInBars() const;                 // 0, 1 or 2
    void setCountInBars (int);

    bool startMidiRecording (juce::String& error);
    bool isMidiRecording() const noexcept           { return midiTake != nullptr; }
    /// The channel notes are being recorded into, or null.
    te::AudioTrack* getMidiRecordingChannel() const;

    /// A take's bookkeeping (used by MIDI recording, and by tests that stand in for Tracktion):
    /// begin notes the channel's current pattern notes; end applies quantize and the mode to
    /// the notes added since, and updates the playlist's copies.
    void beginMidiTake (te::AudioTrack&);
    void endMidiTake();

    //==============================================================================
    /// Renders the song (from the start to the end of the last placement's bar) or the
    /// current pattern (once) to a WAV file, with up to two seconds of tail for reverbs and
    /// releases. Playback stops while it runs.
    struct ExportOptions
    {
        juce::File file;
        bool wholeSong = true;
        double sampleRate = 48000.0;
        int bitDepth = 24;           // 16, 24 or 32 (float)
        /// Only these tracks (and what plays into them), without the master's effects and
        /// fader: a stem. Empty renders the whole mix through the master.
        juce::Array<te::Track*> stemTracks;
    };

    /// A stem: what one insert plays (the channels routed to it, through its effects and
    /// fader), or the channels and audio tracks routed straight to the master ("Master").
    struct Stem
    {
        juce::String name;
        juce::Array<te::Track*> tracks;
    };

    /// One stem per insert something playing in the range (the song, or the current pattern)
    /// is routed to, in mixer order, then "Master" if any such
    /// channel plays straight into the master. (An insert only reached through sends has no
    /// stem of its own: what's sent to it isn't in any stem.)
    juce::Array<Stem> getStems (bool wholeSong) const;

    /// "<project> - <bpm> BPM - <key>" (no key part without a key): export file names.
    juce::String getExportBaseName() const;

    /// Starts rendering on a background thread. onFinished is called on the message thread
    /// with an empty string on success, or what went wrong. Returns null (and sets error) if
    /// there is nothing to render. Deleting the handle cancels the render.
    std::shared_ptr<te::EditRenderer::Handle> exportAudio (const ExportOptions&,
                                                          std::function<void (const juce::String& error)> onFinished,
                                                          juce::String& error);

    /// Peak level meter on the master output.
    te::LevelMeasurer* getMasterMeter() const;

    //==============================================================================
    struct Listener
    {
        virtual ~Listener() = default;
        /// Channels were added, removed, reordered or renamed, or plugins changed.
        virtual void projectStructureChanged() {}
        /// Tempo, time signature, loop, metronome or the current pattern's length changed.
        virtual void projectTransportSettingsChanged() {}
        /// The selected channel or mixer track changed.
        virtual void projectSelectionChanged() {}
        /// Notes in a pattern were added, removed or changed, or another pattern became current.
        virtual void projectNotesChanged() {}
        /// Patterns were added, removed, renamed, recoloured or resized, or another became current.
        virtual void projectPatternsChanged() {}
        /// Placements were added, moved, resized or removed, or the play mode changed.
        virtual void projectPlaylistChanged() {}
    };

    void addListener (Listener* l)      { listeners.add (l); }
    void removeListener (Listener* l)   { listeners.remove (l); }

private:
    Project (TuneEngine&, std::unique_ptr<te::Edit>, juce::File);

    TuneEngine& tuneEngine;
    std::unique_ptr<te::Edit> edit;
    juce::File file;
    juce::ValueTree tuneState, patternsState, playlistState;
    int currentPatternId = 0, currentPatternIndex = 0;
    PlayMode playMode = PlayMode::pattern;

    /// Stops song playback at the end of the song when it isn't looping.
    struct SongEndWatcher  : juce::Timer
    {
        explicit SongEndWatcher (Project& p) : project (p) {}
        void timerCallback() override;
        Project& project;
    };
    SongEndWatcher songEndWatcher { *this };
    te::EditItemID selectedChannelID;
    juce::Array<te::EditItemID> alsoSelectedChannels;   // the rest of a multiple selection
    int shownChannelGroup = 0;                           // saved as TUNE/shownGroup
    juce::ValueTree findChannelGroup (int group) const;
    te::EditItemID selectedMixerTrackID;   // the master: invalid ID with mixerSelected
    te::EditItemID selectedAudioTrackID;   // valid while an audio track is the selection

    // Recording (ProjectAudio.cpp): not saved, not edits.
    te::EditItemID armedTrackID;
    int recordLane = 0;
    bool monitorInput = true;
    void applyRecordTarget();
    void markRecordedClips();
    struct MidiTake
    {
        te::EditItemID track;
        int pattern = 0;
        juce::Array<juce::ValueTree> oldNotes;
    };
    std::unique_ptr<MidiTake> midiTake;
    void stopMidiRecording();
    void setMidiInputsRecording (te::AudioTrack*);
    bool mixerSelected = false;
    te::Plugin::Ptr masterMeterPlugin;
    juce::uint64 changeCounter = 0, savedChangeCounter = 0;
    bool ignoreTreeChanges = false;
    bool forceUnsaved = false;
    bool structureDirty = false, transportDirty = false, selectionDirty = false, notesDirty = false,
         patternsDirty = false, playlistDirty = false;
    juce::ListenerList<Listener> listeners;

    void initialiseTuneState();
    void initialisePatterns();
    void initialisePlaylist();
    double getPlacementLength (const juce::ValueTree&) const;
    double songStartBeat = 0.0;  // where song playback starts and stop returns to
    void ensureMasterMeter();
    void syncTimeline();
    void storeCurrentPattern();
    juce::ValueTree findPattern (int id) const;
    juce::ValueTree findPlacement (int id) const;
    int getPatternAreaStartBar() const;
    int getPatternStartBar (int id) const;
    te::TimeRange getPlayRange() const;
    te::MidiClip* findPlacementClip (te::AudioTrack&, int placementId) const;
    void fillPlacement (te::AudioTrack&, const juce::ValueTree& placement);
    void propagatePatternNotes (te::AudioTrack&, int patternId);
    void removePlacementClips (int placementId);
    juce::String makeUniquePatternName() const;
    /// Gives every automation channel a copy for each pattern (and drops copies of patterns
    /// that have gone). Called by the mutators that add or remove patterns or automation.
    void syncAutomationPatternCopies();
    void writeAutomationCurve (te::Clip&, te::AutomatableParameter&, const juce::Array<AutomationPoint>&);
    // Controller links (ProjectAutomation.cpp).
    te::EditItemID linkingPlugin;
    juce::String linkingParam;
    bool linkingAllProjects = false;
    juce::String roleOf (te::AutomatableParameter&) const;
    te::AutomatableParameter* parameterForRole (const juce::String& role, const juce::String& paramID) const;
    te::MidiClip* addAutomationClipTree (te::AudioTrack&, const juce::ValueTree& props);
    te::MidiClip* getOrCreatePatternClip (te::AudioTrack&, int patternId);
    void flushPluginState();
    bool shouldIgnore (const juce::ValueTree&) const;
    bool writeTo (const juce::File&);
    te::Plugin::Ptr createPlugin (const juce::PluginDescription&, juce::String& error);
    juce::String uniqueChannelName (const juce::String& base) const;
    int findFirstInternalPluginIndex (te::PluginList&) const;
    te::AuxSendPlugin* findSend (te::AudioTrack& from, te::AudioTrack& to) const;
    int getInsertBus (te::AudioTrack& insert) const;

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override;
    void handleAsyncUpdate() override;

    JUCE_DECLARE_WEAK_REFERENCEABLE (Project)
    JUCE_DECLARE_NON_COPYABLE (Project)
};

} // namespace tune

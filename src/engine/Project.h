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

    ~Project() override;

    te::Edit& getEdit() noexcept                { return *edit; }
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

    //==============================================================================
    void play();
    void stop();
    void togglePlay();
    bool isPlaying() const;
    /// The play position in seconds from the start of the current pattern.
    double getPositionSeconds() const;
    void returnToStart();

    double getBpm() const;
    void setBpm (double);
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
    void removeChannel (te::AudioTrack&);
    void renameChannel (te::AudioTrack&, const juce::String&);
    void setChannelColour (te::AudioTrack&, juce::Colour);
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

    /// The channel that live MIDI (computer keyboard, controllers) plays. Not undoable.
    te::AudioTrack* getSelectedChannel() const;
    void setSelectedChannel (te::AudioTrack*);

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
        /// The selected channel changed.
        virtual void projectSelectionChanged() {}
        /// Notes in a pattern were added, removed or changed, or another pattern became current.
        virtual void projectNotesChanged() {}
        /// Patterns were added, removed, renamed, recoloured or resized, or another became current.
        virtual void projectPatternsChanged() {}
    };

    void addListener (Listener* l)      { listeners.add (l); }
    void removeListener (Listener* l)   { listeners.remove (l); }

private:
    Project (TuneEngine&, std::unique_ptr<te::Edit>, juce::File);

    TuneEngine& tuneEngine;
    std::unique_ptr<te::Edit> edit;
    juce::File file;
    juce::ValueTree tuneState, patternsState;
    int currentPatternId = 0, currentPatternIndex = 0;
    te::EditItemID selectedChannelID;
    te::Plugin::Ptr masterMeterPlugin;
    juce::uint64 changeCounter = 0, savedChangeCounter = 0;
    bool ignoreTreeChanges = false;
    bool forceUnsaved = false;
    bool structureDirty = false, transportDirty = false, selectionDirty = false, notesDirty = false,
         patternsDirty = false;
    juce::ListenerList<Listener> listeners;

    void initialiseTuneState();
    void initialisePatterns();
    void ensureMasterMeter();
    void syncTimeline();
    void storeCurrentPattern();
    juce::ValueTree findPattern (int id) const;
    int getPatternStartBar (int id) const;
    juce::String makeUniquePatternName() const;
    te::MidiClip* getOrCreatePatternClip (te::AudioTrack&, int patternId);
    void flushPluginState();
    bool shouldIgnore (const juce::ValueTree&) const;
    bool writeTo (const juce::File&);
    te::Plugin::Ptr createPlugin (const juce::PluginDescription&, juce::String& error);
    int findVolumePluginIndex (te::AudioTrack&) const;

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override;
    void handleAsyncUpdate() override;

    JUCE_DECLARE_NON_COPYABLE (Project)
};

} // namespace tune

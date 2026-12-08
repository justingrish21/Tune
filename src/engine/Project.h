#pragma once

#include "TracktionIncludes.h"

namespace tune
{
class TuneEngine;

/**
    One open project: a Tracktion Edit plus Tune's own settings stored inside it.

    The Edit's ValueTree is the single source of truth. Every user edit goes through the
    Edit's UndoManager, so undo/redo covers everything that is saved in the project
    (tempo, time signature, channels, plugins, plugin order, volume, pan, mute, solo, names).
    Transport state (play position, loop on/off, metronome on/off) is not undoable,
    matching Tracktion and most DAWs.

    Message thread only.
*/
class Project  : private juce::ValueTree::Listener,
                 private juce::AsyncUpdater
{
public:
    static constexpr const char* fileExtension = ".tune";
    static constexpr int maxEffectSlots = 10;
    static constexpr int defaultLoopBars = 1;  // the pattern length; FL starts at one bar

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
    double getPositionSeconds() const;
    void returnToStart();

    double getBpm() const;
    void setBpm (double);
    int getTimeSigNumerator() const;
    int getTimeSigDenominator() const;
    void setTimeSignature (int numerator, int denominator);

    bool isLoopEnabled() const;
    void setLoopEnabled (bool);
    int getLoopBars() const;
    void setLoopBars (int);

    bool isMetronomeEnabled() const;
    void setMetronomeEnabled (bool);

    /// The current bar (0-based) and beats into that bar for the play position.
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
    /// The colours new channels cycle through (also offered in the channel colour menu).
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
    /// The pattern (phase 3: one per project). Each channel's notes live in one MIDI clip on
    /// its track, made on first use, starting at the project start and exactly as long as the
    /// loop (getLoopBars()), which is the pattern length. The step sequencer edits that clip in
    /// sixteenth-note steps; the piano roll edits the same clip freely.
    static constexpr int defaultStepNote = 60;   // C5 in FL naming
    static constexpr int defaultStepVelocity = 100;

    /// Sixteenth notes per bar for the current time signature (16 in 4/4, 12 in 6/8, 12 in 3/4).
    int getStepsPerBar() const;
    /// Sixteenth notes per beat (4 in 4/4, 2 in 6/8).
    int getStepsPerBeat() const;
    int getPatternSteps() const                 { return getStepsPerBar() * getLoopBars(); }
    te::BeatDuration getStepLength() const;

    /// The channel's pattern clip, or null if it has none yet.
    te::MidiClip* getPatternClip (te::AudioTrack&) const;
    /// A step is on when a note starts exactly on it.
    bool isStepOn (te::AudioTrack&, int step) const;
    /// Turns a step on (adds a step-long note at defaultStepNote) or off (removes the notes
    /// starting on it). Undoable; begin an undo step first.
    void setStep (te::AudioTrack&, int step, bool on);
    /// The step under the play position, or -1 when stopped.
    int getPlayingStep() const;

    /// Peak level meter on the master output.
    te::LevelMeasurer* getMasterMeter() const;

    //==============================================================================
    struct Listener
    {
        virtual ~Listener() = default;
        /// Channels were added, removed, reordered or renamed, or plugins changed.
        virtual void projectStructureChanged() {}
        /// Tempo, time signature, loop or metronome changed.
        virtual void projectTransportSettingsChanged() {}
        /// The selected channel changed.
        virtual void projectSelectionChanged() {}
        /// Notes in a pattern were added, removed or changed.
        virtual void projectNotesChanged() {}
    };

    void addListener (Listener* l)      { listeners.add (l); }
    void removeListener (Listener* l)   { listeners.remove (l); }

private:
    Project (TuneEngine&, std::unique_ptr<te::Edit>, juce::File);

    TuneEngine& tuneEngine;
    std::unique_ptr<te::Edit> edit;
    juce::File file;
    juce::ValueTree tuneState;
    juce::CachedValue<int> loopBars;
    te::EditItemID selectedChannelID;
    te::Plugin::Ptr masterMeterPlugin;
    juce::uint64 changeCounter = 0, savedChangeCounter = 0;
    bool ignoreTreeChanges = false;
    bool forceUnsaved = false;
    bool structureDirty = false, transportDirty = false, selectionDirty = false, notesDirty = false;
    juce::ListenerList<Listener> listeners;

    void initialiseTuneState();
    void ensureMasterMeter();
    void updateLoopRange();
    void syncPatternClips();
    te::MidiClip* getOrCreatePatternClip (te::AudioTrack&);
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

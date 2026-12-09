#pragma once

namespace tune::commands
{
/**
    Every user action in Tune is an ApplicationCommand: that gives each one a menu item,
    a keyboard shortcut and one place where it is performed (MainComponent::perform).
    The shortcut list lives in MainComponent::getCommandInfo and in CLAUDE.md.
*/
enum : int
{
    // File
    newProject = 0x2000,
    openProject,
    saveProject,
    saveProjectAs,
    exportAudio,

    // Edit
    undo,
    redo,

    // Transport
    playStop,
    toggleLoop,
    toggleSongMode,
    toggleMetronome,

    // Channels
    addInstrument,
    deleteChannel,
    cloneChannel,
    renameChannel,
    selectNextChannel,
    selectPreviousChannel,
    showInstrumentWindow,
    toggleMute,
    toggleSolo,
    fillEach2Steps,
    fillEach4Steps,
    fillEach8Steps,
    clearSteps,
    moveChannelUp,
    moveChannelDown,
    groupSelectedChannels,
    showNextChannelGroup,

    // Mixer
    addInsert,
    deleteInsert,
    routeToNewInsert,
    freezeChannel,
    bounceChannel,
    routeSelectedChannels,
    routeEachChannel,

    // Audio: recording, and the selected audio clips in the playlist
    toggleRecord,
    togglePunch,
    toggleInputMonitoring,
    addAudioTrack,
    importAudio,
    reverseAudio,
    followTempo,
    sliceAudioOnGrid,
    sliceAudioAtHits,
    sliceAudioToSampler,
    pitchAudioUp,
    pitchAudioDown,
    gainAudioUp,
    gainAudioDown,
    nextTake,
    previousTake,

    // Patterns
    newPattern,
    clonePattern,
    renamePattern,
    deletePattern,
    nextPattern,
    previousPattern,

    // Editing (the playlist or the piano roll, whichever was used last)
    selectAllNotes,
    cutNotes,
    copyNotes,
    pasteNotes,
    duplicateNotes,
    quantizeNotes,
    deleteNotes,

    // View
    togglePlaylist,
    toggleChannelRack,
    togglePianoRoll,
    toggleMixer,
    detachPlaylist,
    detachChannelRack,
    detachPianoRoll,
    detachMixer,
    togglePianoRollFullScreen,
    togglePlaylistFullScreen,
    toggleChannelRackFullScreen,
    toggleMixerFullScreen,
    pianoRollDraw,
    pianoRollPaint,
    pianoRollErase,
    pianoRollSelect,
    pianoRollSlice,
    toggleGhostNotes,
    zoomIn,
    zoomOut,
    toggleBrowser,
    toggleInspector,
    findPlugin,
    findSample,
    addSampleFolder,
    toggleAppearance,

    // Options
    showAudioSettings,
    showPluginManager,
    scanForPlugins,
    toggleTypingKeyboard,
    octaveDown,
    octaveUp,
    showAbout,

    // Recording notes (appended so existing IDs stay put)
    cycleCountIn,
    toggleRecordMode,
    toggleQuantizeOnRecord,

    // v0.11
    showCommandPalette,
    showKeyMenu,
    toggleScaleLock,
    pianoRollChord,
    toggleAutoFreeze,
    showVersions,
    saveAsTemplate,
    saveEffectChain,
    toggleKeyLabels,
};

} // namespace tune::commands

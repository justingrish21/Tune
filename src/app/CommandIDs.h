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

    // Edit
    undo,
    redo,

    // Transport
    playStop,
    toggleLoop,
    toggleMetronome,

    // Channels
    addInstrument,
    deleteChannel,
    renameChannel,
    selectNextChannel,
    selectPreviousChannel,
    showInstrumentWindow,
    toggleMute,
    toggleSolo,

    // Patterns
    newPattern,
    clonePattern,
    renamePattern,
    deletePattern,
    nextPattern,
    previousPattern,

    // Notes (piano roll)
    selectAllNotes,
    cutNotes,
    copyNotes,
    pasteNotes,
    duplicateNotes,
    quantizeNotes,
    deleteNotes,

    // View
    toggleChannelRack,
    togglePianoRoll,
    zoomIn,
    zoomOut,
    toggleBrowser,
    toggleInspector,
    findPlugin,
    toggleAppearance,

    // Options
    showAudioSettings,
    showPluginManager,
    scanForPlugins,
    toggleTypingKeyboard,
    octaveDown,
    octaveUp,
};

} // namespace tune::commands

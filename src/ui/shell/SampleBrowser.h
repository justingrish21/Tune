#pragma once

#include "app/Session.h"
#include "app/AppActions.h"
#include "engine/SampleLibrary.h"
#include "engine/SampleAnalysis.h"
#include "ui/controls/IconButton.h"
#include "ui/controls/SearchField.h"

namespace tune::ui
{
/// Drag-and-drop description of a sample being dragged ("sample:<path>").
juce::var sampleDragDescription (const juce::File&);
/// The file a drag description names, or File() if it isn't a sample.
juce::File sampleFromDragDescription (const juce::var&);

/**
    The browser's Samples tab: the folders the user added, as a tree, plus Favourites;
    typing in the search box lists every matching sample in those folders.

    Click a sample to hear it (loops follow the project tempo; click again to stop),
    double-click or press Return to make a sampler channel, or drag it onto the channel
    rack: onto a channel to replace its sound, below the channels for a new one.
*/
class SampleBrowser  : public juce::Component,
                       private SampleLibrary::Listener,
                       private SampleAnalyser::Listener,
                       private juce::Timer
{
public:
    SampleBrowser (Session&, AppActions&);
    ~SampleBrowser() override;

    void focusSearch();
    /// Opens a folder chooser and adds the chosen folder.
    void chooseFolderToAdd();
    /// Where Escape in the search box sends keyboard focus.
    std::function<void()> onFinishedSearching;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // Used by the tree's items.
    void preview (const juce::File&);
    void togglePreview (const juce::File&);
    bool isPreviewing (const juce::File&) const;
    void addChannel (const juce::File&);
    void replaceSelectedChannelSound (const juce::File&);
    void showFileMenu (const juce::File&);
    void showFolderMenu (const juce::File& folder, bool isLibraryFolder);
    SampleLibrary& getLibrary()             { return library; }
    /// Lists the samples that sound most like this one (Find Similar).
    void findSimilar (const juce::File&);
    /// The key chip and the detail (a loop's tempo, else fallback) a file row shows.
    juce::String keyChipFor (const juce::File&) const;
    juce::String detailFor (const juce::File&, const juce::String& fallback) const;

private:
    class Tree;
    class RootItem;
    class FolderItem;
    class FavouritesItem;
    class FileItem;

    Session& session;
    AppActions& actions;
    SampleLibrary& library;
    SampleAnalyser& analyser;

    SearchField search { "Search samples" };
    IconButton addFolderButton { "folder-plus", "Add a folder of samples (Ctrl+Shift+O)" };
    IconButton refreshButton { "refresh-cw", "Look for new samples in the folders" };
    juce::ComboBox tagBox, keyBox, tempoBox;
    IconButton syncButton { "metronome", "Preview in the project's tempo and key" };
    IconButton similarButton { "x", "Show every sample again", IconButton::Style::filled };
    juce::File similarTo;
    bool analysisDirty = false;
    juce::uint32 lastRebuild = 0;
    std::unique_ptr<Tree> tree;
    std::unique_ptr<RootItem> root;
    juce::TextButton emptyAddButton { "Add Folder..." };
    IconButton previewButton { "play", "Play or stop the sample (Escape stops it)" };
    juce::Rectangle<int> previewBar;      // the bar at the bottom: what was heard last, and how far in
    juce::File barFile;
    int shownProgressPixels = -1;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::XmlElement> openness;   // the folder tree's, kept while searching
    juce::String emptyMessage;
    bool projectWasPlaying = false;

    void rebuild();
    bool isFiltering() const;
    bool passesFilters (const SampleInfo&) const;
    void filtersChanged();
    void sampleAnalysisChanged() override   { analysisDirty = true; }
    void sampleLibraryChanged() override    { rebuild(); }
    void sampleIndexChanged() override      { if (search.getText().trim().isNotEmpty() || isFiltering()) rebuild(); }
    void timerCallback() override;
    juce::File selectedFile() const;
    void previewStateChanged();
    void paintPreviewBar (juce::Graphics&);
    juce::Rectangle<int> progressArea() const;
    juce::Rectangle<int> barText() const; // the preview bar between the play button and the sync toggle

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleBrowser)
};

} // namespace tune::ui

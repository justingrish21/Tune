#include "SampleBrowser.h"
#include "engine/SamplePreview.h"
#include "engine/SamplerPlugin.h"
#include "engine/Music.h"
#include "ui/design/PanelChrome.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"

namespace tune::ui
{
static constexpr int sampleRowHeight = 26;
static constexpr const char* opennessKey = "tune.samples.openness";
static const juce::String dragPrefix ("sample:");

juce::var sampleDragDescription (const juce::File& f)
{
    return dragPrefix + f.getFullPathName();
}

juce::File sampleFromDragDescription (const juce::var& description)
{
    const auto s = description.toString();

    if (! s.startsWith (dragPrefix))
        return {};

    const auto path = s.substring (dragPrefix.length());
    return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

static juce::String revealLabel()
{
   #if JUCE_MAC
    return "Show in Finder";
   #else
    return "Show in Explorer";
   #endif
}

static void sortByName (juce::Array<juce::File>& files)
{
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getFileName().compareNatural (b.getFileName()) < 0;
    });
}

//==============================================================================
/**
    Draws an item row: icon, name, optional detail and key chip on the right, the selection
    tint and hover. Counts and keys are numbers-ish, so they're in the mono face.
*/
static void paintRow (juce::Graphics& g, juce::TreeViewItem& item, int w, int h, const juce::String& icon,
                      juce::Colour iconColour, const juce::String& name, const juce::String& detail, bool bold,
                      const juce::String& keyChip = {})
{
    const auto& c = colours();
    auto r = juce::Rectangle<int> (w, h);
    auto* view = item.getOwnerView();
    const bool focused = view != nullptr && view->hasKeyboardFocus (true);

    if (item.isSelected())
    {
        const auto tint = r.toFloat().reduced (0.0f, 1.0f).withTrimmedRight ((float) metrics::s);
        g.setColour (c.accentSubtle.withMultipliedAlpha (focused ? 1.4f : 1.0f));
        g.fillRoundedRectangle (tint, metrics::radius);
    }

    r.removeFromLeft (metrics::xs);
    icons::draw (g, icon, r.removeFromLeft (16).toFloat().withSizeKeepingCentre (14.0f, 14.0f), iconColour);
    r.removeFromLeft (metrics::s);
    r.removeFromRight (metrics::s + metrics::xs);

    if (keyChip.isNotEmpty())
    {
        const auto font = fonts::monoMedium (fonts::caption - 1.0f);
        const int cw = (int) juce::GlyphArrangement::getStringWidth (font, keyChip) + 12;
        const auto chip = r.removeFromRight (cw).toFloat().withSizeKeepingCentre ((float) cw, 16.0f);
        g.setColour (c.sunken);
        g.fillRoundedRectangle (chip, chip.getHeight() * 0.5f);
        g.setColour (c.textPrimary);
        g.setFont (font);
        g.drawText (keyChip, chip, juce::Justification::centred, false);
        r.removeFromRight (metrics::xs);
    }

    if (detail.isNotEmpty())
    {
        const bool numeric = detail.containsOnly ("0123456789");
        const auto font = numeric ? fonts::mono (fonts::caption) : fonts::regular (fonts::caption);
        g.setColour (c.textSecondary);
        g.setFont (font);
        const auto dw = juce::jmin (r.getWidth() / 2, (int) juce::GlyphArrangement::getStringWidth (font, detail) + 2);
        g.drawText (detail, r.removeFromRight (dw), juce::Justification::centredRight, true);
        r.removeFromRight (metrics::xs);
    }

    g.setColour (c.textPrimary);
    g.setFont (bold ? fonts::semibold (fonts::body) : fonts::regular (fonts::body));
    g.drawText (name, r, juce::Justification::centredLeft, true);
}

//==============================================================================
class SampleBrowser::FileItem  : public juce::TreeViewItem
{
public:
    FileItem (SampleBrowser& o, juce::File f, juce::String d = {})
        : owner (o), file (std::move (f)), detail (std::move (d)) {}

    const juce::File& getFile() const               { return file; }

    bool mightContainSubItems() override            { return false; }
    juce::String getUniqueName() const override     { return file.getFullPathName(); }
    int getItemHeight() const override              { return sampleRowHeight; }
    juce::var getDragSourceDescription() override   { return sampleDragDescription (file); }
    juce::String getTooltip() override              { return file.getFullPathName() + "\nClick to hear it. Double-click or drag to the channel rack to use it."; }

    void paintItem (juce::Graphics& g, int w, int h) override
    {
        const auto& c = colours();
        const bool playing = owner.isPreviewing (file);
        const auto shownDetail = owner.detailFor (file, detail);
        const auto detailText = owner.getLibrary().isFavourite (file)
                                  ? (juce::String::fromUTF8 ("\xe2\x98\x85 ") + shownDetail).trim() : shownDetail;

        paintRow (g, *this, w, h, playing ? "volume-2" : "audio-waveform", playing ? c.accent : c.textSecondary,
                  file.getFileNameWithoutExtension(), detailText, false, owner.keyChipFor (file));
    }

    void itemSelectionChanged (bool isNowSelected) override
    {
        // Right-clicking selects too, but shouldn't start a preview.
        if (isNowSelected && ! juce::ModifierKeys::currentModifiers.isPopupMenu())
        {
            selectedAt = juce::Time::getMillisecondCounter();
            owner.preview (file);
        }
    }

    void itemClicked (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            owner.showFileMenu (file);
            return;
        }

        // A click on the sample that was already selected plays it again, or stops it.
        if (juce::Time::getMillisecondCounter() - selectedAt > 300)
            owner.togglePreview (file);
    }

    void itemDoubleClicked (const juce::MouseEvent&) override
    {
        owner.addChannel (file);
    }

private:
    SampleBrowser& owner;
    juce::File file;
    juce::String detail;
    juce::uint32 selectedAt = 0;
};

//==============================================================================
/** Folder and Favourites rows share the chevron. */
static void paintChevron (juce::Graphics& g, juce::Rectangle<float> area, bool open)
{
    icons::draw (g, open ? "chevron-down" : "chevron-right", area.withSizeKeepingCentre (12.0f, 12.0f), colours().textTertiary);
}

class SampleBrowser::FolderItem  : public juce::TreeViewItem
{
public:
    FolderItem (SampleBrowser& o, juce::File f, bool isLibraryFolder)
        : owner (o), folder (std::move (f)), libraryFolder (isLibraryFolder) {}

    bool mightContainSubItems() override            { return true; }
    juce::String getUniqueName() const override     { return folder.getFullPathName(); }
    int getItemHeight() const override              { return sampleRowHeight; }
    bool canBeSelected() const override             { return true; }
    juce::String getTooltip() override              { return folder.getFullPathName(); }

    void paintItem (juce::Graphics& g, int w, int h) override
    {
        const bool missing = libraryFolder && ! folder.isDirectory();
        paintRow (g, *this, w, h, isOpen() ? "folder-open" : "folder", colours().textSecondary,
                  folder.getFileName().isEmpty() ? folder.getFullPathName() : folder.getFileName(),
                  missing ? "Not found" : juce::String (owner.getLibrary().getFileCount (folder)), libraryFolder);
    }

    void paintOpenCloseButton (juce::Graphics& g, const juce::Rectangle<float>& area, juce::Colour, bool) override
    {
        paintChevron (g, area, isOpen());
    }

    void itemOpennessChanged (bool isNowOpen) override
    {
        if (isNowOpen && getNumSubItems() == 0)
            populate();
    }

    void itemClicked (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            owner.showFolderMenu (folder, libraryFolder);
    }

    void itemDoubleClicked (const juce::MouseEvent&) override
    {
        setOpen (! isOpen());
    }

private:
    SampleBrowser& owner;
    juce::File folder;
    bool libraryFolder;

    void populate()
    {
        auto folders = folder.findChildFiles (juce::File::findDirectories, false);
        auto files = folder.findChildFiles (juce::File::findFiles, false, SamplerPlugin::getWildcard());
        sortByName (folders);
        sortByName (files);

        for (auto& f : folders)
            addSubItem (new FolderItem (owner, f, false));

        for (auto& f : files)
            addSubItem (new FileItem (owner, f));
    }
};

//==============================================================================
class SampleBrowser::FavouritesItem  : public juce::TreeViewItem
{
public:
    explicit FavouritesItem (SampleBrowser& o) : owner (o)
    {
        auto files = owner.getLibrary().getFavourites();
        sortByName (files);

        for (auto& f : files)
            addSubItem (new FileItem (owner, f, f.getParentDirectory().getFileName()));
    }

    bool mightContainSubItems() override            { return true; }
    juce::String getUniqueName() const override     { return "favourites"; }
    int getItemHeight() const override              { return sampleRowHeight; }

    void paintItem (juce::Graphics& g, int w, int h) override
    {
        paintRow (g, *this, w, h, "star", colours().warning, "Favourites", juce::String (getNumSubItems()), true);
    }

    void paintOpenCloseButton (juce::Graphics& g, const juce::Rectangle<float>& area, juce::Colour, bool) override
    {
        paintChevron (g, area, isOpen());
    }

    void itemDoubleClicked (const juce::MouseEvent&) override
    {
        setOpen (! isOpen());
    }

private:
    SampleBrowser& owner;
};

//==============================================================================
class SampleBrowser::RootItem  : public juce::TreeViewItem
{
public:
    bool mightContainSubItems() override            { return true; }
    juce::String getUniqueName() const override     { return "root"; }
};

//==============================================================================
class SampleBrowser::Tree  : public juce::TreeView
{
public:
    explicit Tree (SampleBrowser& o) : owner (o)
    {
        setRootItemVisible (false);
        setIndentSize (14);
        setColour (backgroundColourId, juce::Colours::transparentBlack);
        setColour (linesColourId, juce::Colours::transparentBlack);
        setColour (selectedItemBackgroundColourId, juce::Colours::transparentBlack);
        setColour (dragAndDropIndicatorColourId, juce::Colours::transparentBlack);
        setOpenCloseButtonsVisible (true);
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key.isKeyCode (juce::KeyPress::returnKey))
        {
            if (auto* fileItem = dynamic_cast<FileItem*> (getSelectedItem (0)))
            {
                owner.addChannel (fileItem->getFile());
                return true;
            }
        }

        if (key.isKeyCode (juce::KeyPress::escapeKey))
        {
            owner.session.engine().getSamplePreview().stop();
            return true;
        }

        return juce::TreeView::keyPressed (key);
    }

    void focusGained (FocusChangeType) override     { repaint(); }
    void focusLost (FocusChangeType) override       { repaint(); }

private:
    SampleBrowser& owner;
};

//==============================================================================
SampleBrowser::SampleBrowser (Session& s, AppActions& a)
    : session (s), actions (a), library (s.engine().getSampleLibrary()), analyser (s.engine().getSampleAnalyser())
{
    setOpaque (true);
    auto& settings = session.engine().getSettings();

    // Filters: by what the analysis found (tag, key, tempo). Remembered.
    tagBox.addItem ("Sound", 1);
    for (int i = 0; i < analysis::allTags.size(); ++i)
        tagBox.addItem (analysis::allTags[i].substring (0, 1).toUpperCase() + analysis::allTags[i].substring (1), i + 2);

    keyBox.addItem ("Key", 1);
    for (int tonic = 0; tonic < 12; ++tonic)
        for (bool minor : { false, true })
            keyBox.addItem (music::keyName ({ tonic, minor }), 2 + tonic * 2 + (minor ? 1 : 0));

    tempoBox.addItem ("BPM", 1);
    tempoBox.addItem ("Project", 2);
    tempoBox.addItem ("< 90", 3);
    tempoBox.addItem ("90-109", 4);
    tempoBox.addItem ("110-129", 5);
    tempoBox.addItem ("130-149", 6);
    tempoBox.addItem ("150+", 7);

    const auto savedTag = analysis::allTags.indexOf (settings.getValue ("tune.samples.filterTag"));
    tagBox.setSelectedId (savedTag >= 0 ? savedTag + 2 : 1, juce::dontSendNotification);
    const auto savedKey = music::parseKey (settings.getValue ("tune.samples.filterKey"));
    keyBox.setSelectedId (savedKey ? 2 + savedKey->tonic * 2 + (savedKey->minor ? 1 : 0) : 1, juce::dontSendNotification);
    tempoBox.setSelectedId (juce::jlimit (1, 7, settings.getIntValue ("tune.samples.filterTempo", 1)), juce::dontSendNotification);

    tagBox.setTooltip ("Show one kind of sound (worked out from the name and the sound)");
    keyBox.setTooltip ("Show samples in this key, or its relative major or minor");
    tempoBox.setTooltip ("Show loops at these tempos");

    for (auto* box : { &tagBox, &keyBox, &tempoBox })
    {
        box->getProperties().set ("compact", true);
        box->onChange = [this] { filtersChanged(); };
        addAndMakeVisible (*box);
    }

    syncButton.setClickingTogglesState (true);
    syncButton.setToggleState (settings.getBoolValue ("tune.samples.syncPreview", false), juce::dontSendNotification);
    syncButton.onClick = [this]
    {
        session.engine().getSettings().setValue ("tune.samples.syncPreview", syncButton.getToggleState());
        actions.flash (syncButton.getToggleState() ? "Previews play in the project's tempo and key."
                                                   : "Previews play as recorded.");

        if (auto& p = session.engine().getSamplePreview(); p.isPlaying())
            preview (p.getFile());
    };
    addAndMakeVisible (syncButton);

    similarButton.onClick = [this] { similarTo = juce::File(); rebuild(); };
    addChildComponent (similarButton);
    analyser.addListener (this);

    search.onChange = [this] { rebuild(); };
    search.onEscape = [this] { if (onFinishedSearching) onFinishedSearching(); };
    search.onNavigationKey = [this] (const juce::KeyPress& key)
    {
        if (tree->getNumSelectedItems() == 0 && tree->getRootItem() != nullptr && tree->getRootItem()->getNumSubItems() > 0)
        {
            tree->getRootItem()->getSubItem (0)->setSelected (true, true);
            if (! key.isKeyCode (juce::KeyPress::returnKey))
                return true;
        }

        return tree->keyPressed (key);
    };
    addAndMakeVisible (search);

    addFolderButton.onClick = [this] { chooseFolderToAdd(); };
    refreshButton.onClick = [this] { library.reindex(); rebuild(); };
    addAndMakeVisible (addFolderButton);
    addAndMakeVisible (refreshButton);

    tree = std::make_unique<Tree> (*this);
    addAndMakeVisible (*tree);

    emptyAddButton.getProperties().set ("primary", true);
    emptyAddButton.onClick = [this] { chooseFolderToAdd(); };
    addChildComponent (emptyAddButton);

    previewButton.onClick = [this]
    {
        auto& p = session.engine().getSamplePreview();
        if (p.isPlaying())
            p.stop();
        else if (auto f = selectedFile(); f != juce::File())
            preview (f);
        else if (barFile.existsAsFile())
            preview (barFile);
    };
    addAndMakeVisible (previewButton);

    session.engine().getSamplePreview().onStateChanged = [this] { previewStateChanged(); };
    startTimerHz (5);
    openness = juce::parseXML (session.engine().getSettings().getValue (opennessKey));
    library.addListener (this);
    rebuild();
}

SampleBrowser::~SampleBrowser()
{
    analyser.removeListener (this);
    library.removeListener (this);
    auto& preview = session.engine().getSamplePreview();
    preview.onStateChanged = nullptr;
    preview.stop();
    // Remember which folders were open for next time.
    if (search.getText().trim().isEmpty() && tree->getRootItem() != nullptr)
        openness = tree->getOpennessState (false);

    if (openness != nullptr)
        session.engine().getSettings().setValue (opennessKey, openness->toString (juce::XmlElement::TextFormat().singleLine()));

    tree->setRootItem (nullptr);
}

void SampleBrowser::focusSearch()
{
    search.focus();
}

void SampleBrowser::chooseFolderToAdd()
{
    chooser = std::make_unique<juce::FileChooser> ("Add a Folder of Samples",
                                                   library.getFolders().isEmpty() ? juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                                                                                  : library.getFolders().getLast().getParentDirectory());

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<SampleBrowser> (this)] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File())
            return;

        if (! safe->library.addFolder (fc.getResult()) && safe->library.getFolders().contains (fc.getResult()))
            safe->actions.flash ("That folder is already in the browser");
    });
}

/** The item showing a file, among the items listed so far (closed folders aren't searched). */
static juce::TreeViewItem* findFileItem (juce::TreeViewItem& parent, const juce::File& f)
{
    for (int i = 0; i < parent.getNumSubItems(); ++i)
    {
        auto* item = parent.getSubItem (i);

        if (item->getUniqueName() == f.getFullPathName() && ! item->mightContainSubItems())
            return item;

        if (item->isOpen())
            if (auto* found = findFileItem (*item, f))
                return found;
    }

    return nullptr;
}

bool SampleBrowser::isFiltering() const
{
    return tagBox.getSelectedId() > 1 || keyBox.getSelectedId() > 1 || tempoBox.getSelectedId() > 1
            || similarTo != juce::File();
}

bool SampleBrowser::passesFilters (const SampleInfo& info) const
{
    if (const auto tag = tagBox.getSelectedId(); tag > 1 && ! info.tags.contains (analysis::allTags[tag - 2]))
        return false;

    if (const auto id = keyBox.getSelectedId(); id > 1)
    {
        // The key or its relative: an Am sample fits a C filter.
        const music::Key wanted { (id - 2) / 2, (id - 2) % 2 == 1 };
        const auto key = music::parseKey (info.key);

        if (! key || music::semitonesToKey (*key, wanted) != 0)
            return false;
    }

    if (const auto id = tempoBox.getSelectedId(); id > 1)
    {
        const auto bpm = info.bpm;

        if (bpm <= 0.0)
            return false;

        if (id == 2)
        {
            const auto project = session.project().getBpm();
            return std::abs (bpm / project - 1.0) <= 0.04;
        }

        static const double lows[] = { 0.0, 90.0, 110.0, 130.0, 150.0 };
        static const double highs[] = { 90.0, 110.0, 130.0, 150.0, 1000.0 };
        return bpm >= lows[id - 3] && bpm < highs[id - 3];
    }

    return true;
}

void SampleBrowser::filtersChanged()
{
    auto& settings = session.engine().getSettings();
    const auto tag = tagBox.getSelectedId();
    settings.setValue ("tune.samples.filterTag", tag > 1 ? analysis::allTags[tag - 2] : juce::String());
    settings.setValue ("tune.samples.filterKey", keyBox.getSelectedId() > 1 ? keyBox.getText() : juce::String());
    settings.setValue ("tune.samples.filterTempo", tempoBox.getSelectedId());
    rebuild();
}

void SampleBrowser::findSimilar (const juce::File& f)
{
    if (! analyser.getOrAnalyse (f))
    {
        actions.flash ("Couldn't read " + f.getFileName() + ".");
        return;
    }

    similarTo = f;
    rebuild();
}

juce::String SampleBrowser::keyChipFor (const juce::File& f) const
{
    if (const auto info = analyser.get (f); info && info->key.isNotEmpty())
        return info->key;

    return music::keyFromFileName (f.getFileNameWithoutExtension());
}

juce::String SampleBrowser::detailFor (const juce::File& f, const juce::String& fallback) const
{
    if (const auto info = analyser.get (f); info && info->bpm > 0.0)
        return music::formatBpm (info->bpm);

    return fallback;
}

void SampleBrowser::rebuild()
{
    lastRebuild = juce::Time::getMillisecondCounter();
    analysisDirty = false;

    const auto query = search.getText().trim();
    const bool filtering = isFiltering();
    const bool searching = query.isNotEmpty() || filtering;
    const auto selected = selectedFile();

    // Keep the folder tree's open folders while a search replaces it.
    if (tree->getRootItem() != nullptr && tree->getRootItem()->getNumSubItems() > 0
         && dynamic_cast<FileItem*> (tree->getRootItem()->getSubItem (0)) == nullptr)
        openness = tree->getOpennessState (true);

    tree->setRootItem (nullptr);
    root = std::make_unique<RootItem>();

    if (searching)
    {
        juce::Array<juce::File> files;

        if (! filtering)
        {
            files = library.search (query);
        }
        else
        {
            // Filters need the analysis: files not analysed yet are left out until they are.
            const auto candidates = query.isNotEmpty() ? library.search (query, SampleLibrary::maxIndexedFiles)
                                                       : library.getIndexedFiles();
            const auto reference = similarTo != juce::File() ? analyser.get (similarTo) : std::optional<SampleInfo>();
            std::vector<std::pair<float, juce::File>> ranked;

            for (auto& f : candidates)
            {
                if (f == similarTo)
                    continue;

                const auto info = analyser.get (f);

                if (! info || ! passesFilters (*info))
                    continue;

                ranked.push_back ({ reference ? analysis::distance (*reference, *info) : 0.0f, f });

                if (! reference && ranked.size() >= 500)
                    break;
            }

            // Find Similar: the closest first, the 40 closest.
            if (reference)
            {
                std::stable_sort (ranked.begin(), ranked.end(), [] (auto& a, auto& b) { return a.first < b.first; });
                ranked.resize (juce::jmin (ranked.size(), (size_t) 40));
            }

            for (auto& r : ranked)
                files.add (r.second);
        }

        for (auto& f : files)
        {
            juce::String where;
            for (auto& folder : library.getFolders())
                if (f.isAChildOf (folder))
                    where = f.getParentDirectory().getRelativePathFrom (folder.getParentDirectory());

            root->addSubItem (new FileItem (*this, f, where));
        }
    }
    else
    {
        if (! library.getFavourites().isEmpty())
            root->addSubItem (new FavouritesItem (*this));

        for (auto& folder : library.getFolders())
            root->addSubItem (new FolderItem (*this, folder, true));
    }

    tree->setRootItem (root.get());
    root->setOpen (true);

    if (! searching)
    {
        if (openness != nullptr)
            tree->restoreOpennessState (*openness, true);
        else if (root->getNumSubItems() > 0)
            root->getSubItem (0)->setOpen (true);   // first launch: open the first folder
    }

    // Keep the same sample selected if it is still listed, without previewing it again.
    if (selected != juce::File())
        if (auto* item = findFileItem (*root, selected))
            item->setSelected (true, true, juce::dontSendNotification);

    if (library.getFolders().isEmpty())
        emptyMessage = "Add a folder of samples to browse it here.\nDrag a sample to the channel rack to use it.";
    else if (searching && root->getNumSubItems() == 0)
        emptyMessage = library.isIndexing() ? "Looking through your folders..."
                     : (filtering && analyser.getNumPending() > 0) ? "Listening to your samples (" + juce::String (analyser.getNumPending()) + " to go)..."
                     : query.isNotEmpty() ? "No samples match \"" + query + "\"."
                     : "No samples match these filters.";
    else
        emptyMessage.clear();

    similarButton.setLabel (similarTo != juce::File() ? "Like " + similarTo.getFileNameWithoutExtension() : juce::String());
    similarButton.setVisible (similarTo != juce::File());

    emptyAddButton.setVisible (library.getFolders().isEmpty());
    refreshButton.setVisible (! library.getFolders().isEmpty());
    resized();
    repaint();
}

juce::File SampleBrowser::selectedFile() const
{
    if (auto* item = dynamic_cast<FileItem*> (tree->getSelectedItem (0)))
        return item->getFile();

    return {};
}

//==============================================================================
void SampleBrowser::preview (const juce::File& f)
{
    SamplePreview::Sync sync;

    // In sync: a loop plays at the project tempo, a tonal sound in the project key.
    if (syncButton.getToggleState())
    {
        if (const auto info = analyser.get (f))
        {
            if (info->tags.contains ("loop"))
                sync.sourceBpm = info->bpm;

            const auto from = music::parseKey (info->key);
            const auto to = music::parseKey (session.project().getKey());

            if (from && to)
                sync.semitones = music::semitonesToKey (*from, *to);
        }
    }

    session.engine().getSamplePreview().play (f, &session.project().getEdit(), sync);
}

void SampleBrowser::togglePreview (const juce::File& f)
{
    if (isPreviewing (f))
        session.engine().getSamplePreview().stop();
    else
        preview (f);
}

bool SampleBrowser::isPreviewing (const juce::File& f) const
{
    return session.engine().getSamplePreview().getFile() == f;
}

void SampleBrowser::addChannel (const juce::File& f)
{
    session.engine().getSamplePreview().stop();
    actions.addSamplerChannel (f);
}

void SampleBrowser::replaceSelectedChannelSound (const juce::File& f)
{
    if (auto* track = session.project().getSelectedChannel())
        actions.setChannelSample (track->itemID, f);
}

void SampleBrowser::showFileMenu (const juce::File& f)
{
    const bool fav = library.isFavourite (f);
    auto* selectedChannel = session.project().getSelectedChannel();

    juce::PopupMenu m;
    m.addItem ("Add as New Channel", [this, f] { addChannel (f); });
    m.addItem ("Use for " + (selectedChannel != nullptr ? "\"" + selectedChannel->getName() + "\"" : juce::String ("Selected Channel")),
               selectedChannel != nullptr, false, [this, f] { replaceSelectedChannelSound (f); });
    m.addItem ("Find Similar Sounds", [this, f] { findSimilar (f); });
    m.addSeparator();
    m.addItem (fav ? "Remove from Favourites" : "Add to Favourites", [this, f, fav] { library.setFavourite (f, ! fav); });
    m.addItem (revealLabel(), [f] { f.revealToUser(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

void SampleBrowser::showFolderMenu (const juce::File& folder, bool isLibraryFolder)
{
    juce::PopupMenu m;
    m.addItem (revealLabel(), [folder] { folder.revealToUser(); });

    if (isLibraryFolder)
    {
        m.addItem ("Look for New Samples", [this] { library.reindex(); rebuild(); });
        m.addSeparator();
        m.addItem ("Remove from Browser", [this, folder] { library.removeFolder (folder); });
    }
    else
    {
        m.addItem ("Add as Browser Folder", ! library.getFolders().contains (folder), false,
                   [this, folder] { library.addFolder (folder); });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

//==============================================================================

void SampleBrowser::timerCallback()
{
    // Starting the project stops a preview, as in FL Studio.
    const bool playing = session.project().isPlaying();

    if (playing && ! projectWasPlaying)
        session.engine().getSamplePreview().stop();

    projectWasPlaying = playing;

    // New analysis results: a filtered list may grow (at most once a second); otherwise
    // only the rows' key chips and tempos change.
    if (analysisDirty)
    {
        if (! isFiltering())
        {
            analysisDirty = false;
            tree->repaint();
            repaint (previewBar);
        }
        else if (juce::Time::getMillisecondCounter() - lastRebuild > 1000)
        {
            rebuild();
        }
    }

    // Move the preview bar a pixel at a time.
    if (auto& p = session.engine().getSamplePreview(); p.isPlaying() && ! previewBar.isEmpty())
    {
        const auto area = progressArea();
        const int pixels = juce::roundToInt (juce::jlimit (0.0, 1.0, p.getProgress()) * area.getWidth());

        if (pixels != shownProgressPixels)
        {
            shownProgressPixels = pixels;
            repaint (previewBar);
        }
    }
}

bool SampleBrowser::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::escapeKey) && session.engine().getSamplePreview().isPlaying())
    {
        session.engine().getSamplePreview().stop();
        return true;
    }

    return false;
}

void SampleBrowser::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.panel);

    if (emptyMessage.isNotEmpty())
    {
        auto area = tree->getBounds().reduced (metrics::l).removeFromTop (90);
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawFittedText (emptyMessage, area, juce::Justification::centredTop, 4);
    }

    if (! previewBar.isEmpty())
        paintPreviewBar (g);
}

//==============================================================================
void SampleBrowser::previewStateChanged()
{
    auto& p = session.engine().getSamplePreview();
    const bool playing = p.isPlaying();

    if (playing)
        barFile = p.getFile();

    previewButton.setIcon (playing ? "square" : "play");
    shownProgressPixels = -1;
    // Only a playing preview moves the bar, so only then does it repaint often.
    startTimerHz (playing ? 20 : 5);
    tree->repaint();
    repaint (previewBar);
}

static juce::String formatSeconds (double s)
{
    const auto whole = juce::jmax (0, (int) std::floor (s));
    return juce::String (whole / 60) + ":" + juce::String (whole % 60).paddedLeft ('0', 2);
}

juce::Rectangle<int> SampleBrowser::barText() const
{
    return previewBar.reduced (metrics::s + 2, 0).withTrimmedLeft (28 + metrics::s).withTrimmedRight (28 + metrics::s);
}

juce::Rectangle<int> SampleBrowser::progressArea() const
{
    auto inner = barText();
    return inner.removeFromBottom (inner.getHeight() / 2).removeFromTop (4).translated (0, 2);
}

void SampleBrowser::paintPreviewBar (juce::Graphics& g)
{
    const auto& c = colours();
    chrome::fillWell (g, previewBar.toFloat());

    auto& p = session.engine().getSamplePreview();
    const bool playing = p.isPlaying();
    auto text = barText();
    auto top = text.removeFromTop (text.getHeight() / 2).withTrimmedTop (4);

    if (barFile == juce::File())
    {
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::caption));
        const auto pending = analyser.getNumPending();
        g.drawText (pending > 0 ? "Click a sample to hear it. Listening to " + juce::String (pending) + " more..."
                                : juce::String ("Click a sample to hear it"),
                    barText(),
                    juce::Justification::centredLeft, true);
        return;
    }

    const auto length = playing ? p.getLengthSeconds() : 0.0;
    const auto progress = playing ? juce::jlimit (0.0, 1.0, p.getProgress()) : 0.0;

    if (length > 0.0)
    {
        const auto time = formatSeconds (progress * length) + " / " + formatSeconds (length);
        const auto font = fonts::mono (fonts::caption);
        const int tw = (int) juce::GlyphArrangement::getStringWidth (font, time) + 2;
        g.setColour (c.textSecondary);
        g.setFont (font);
        g.drawText (time, top.removeFromRight (tw), juce::Justification::centredRight, false);
        top.removeFromRight (metrics::s);
    }

    g.setColour (c.textPrimary);
    g.setFont (fonts::medium (fonts::caption + 1.0f));
    g.drawText (barFile.getFileNameWithoutExtension(), top, juce::Justification::centredLeft, true);

    const auto track = progressArea().toFloat();
    g.setColour (c.track);
    g.fillRoundedRectangle (track, track.getHeight() * 0.5f);

    if (progress > 0.0)
    {
        g.setColour (c.accent);
        g.fillRoundedRectangle (track.withWidth (juce::jmax (track.getHeight(), track.getWidth() * (float) progress)),
                                track.getHeight() * 0.5f);
    }
}

void SampleBrowser::resized()
{
    auto r = getLocalBounds();
    auto header = r.removeFromTop (44).reduced (metrics::m, 0);
    addFolderButton.setBounds (header.removeFromRight (28).withSizeKeepingCentre (28, 28));
    header.removeFromRight (metrics::xs);
    refreshButton.setBounds (header.removeFromRight (28).withSizeKeepingCentre (28, 28));

    r.reduce (metrics::m, 0);
    search.setBounds (r.removeFromTop (30));
    r.removeFromTop (metrics::s);

    // Filters: tag, key, tempo.
    auto filters = r.removeFromTop (metrics::controlHeight);
    const auto boxWidth = (filters.getWidth() - 2 * metrics::xs) / 3;

    for (auto* box : { &tagBox, &keyBox, &tempoBox })
    {
        box->setBounds (filters.removeFromLeft (boxWidth));
        filters.removeFromLeft (metrics::xs);
    }

    r.removeFromTop (metrics::s);

    if (similarButton.isVisible())
    {
        auto row = r.removeFromTop (metrics::controlHeight);
        similarButton.setBounds (row.withWidth (juce::jmin (row.getWidth(), similarButton.getIdealWidth (row.getHeight()))));
        r.removeFromTop (metrics::s);
    }

    const bool showBar = ! library.getFolders().isEmpty();
    previewBar = showBar ? r.removeFromBottom (44 + metrics::m).withTrimmedBottom (metrics::m).withTrimmedTop (metrics::s)
                         : juce::Rectangle<int>();
    previewButton.setVisible (showBar);
    previewButton.setBounds (previewBar.reduced (metrics::s, 0).removeFromLeft (28).withSizeKeepingCentre (28, 28));
    syncButton.setVisible (showBar);
    syncButton.setBounds (previewBar.reduced (metrics::s, 0).removeFromRight (28).withSizeKeepingCentre (28, 28));

    tree->setBounds (r.withTrimmedLeft (-metrics::xs).withRight (getWidth()));

    auto buttons = tree->getBounds().reduced (metrics::l).withTrimmedTop (64);
    const int bw = juce::jmin (180, buttons.getWidth());
    emptyAddButton.setBounds (buttons.removeFromTop (metrics::controlHeight).withSizeKeepingCentre (bw, metrics::controlHeight));
}

} // namespace tune::ui

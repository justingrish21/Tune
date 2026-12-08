#pragma once

#include "Project.h"

#include <atomic>
#include <thread>

namespace tune
{
/**
    The export pack: the mix as WAV and/or MP3, and a WAV stem per insert, in one go. Files
    are named after the project, tempo and key (Project::getExportBaseName); stems go in a
    "<name> Stems" folder beside the mix. Renders run one after another on Tracktion's render
    thread; MP3s are encoded (LAME, constant bit rate) on a thread of their own. An MP3 needs
    44.1 or 48 kHz, so at 88.2 or 96 kHz it is rendered again at half the rate.

    Message-thread object. Deleting it cancels whatever is running; files already written
    stay.
*/
class ExportPack
{
public:
    struct Options
    {
        juce::File folder;
        bool wholeSong = true;       // else the current pattern
        double sampleRate = 48000.0;
        int bitDepth = 24;           // WAV: 16, 24 or 32 (float)
        bool wav = true, mp3 = false, stems = false;
        int mp3Kbps = 320;
    };

    ExportPack (Project&, Options);
    ~ExportPack();

    /// The files this would write, in order (the mix, its MP3, then the stems).
    juce::Array<juce::File> getTargets() const;

    /// Starts; false (and error) when there's nothing to export.
    bool start (juce::String& error);

    double getProgress() const;          // 0..1 over the whole pack
    juce::String getStatus() const;      // "Rendering stem 2 of 5 (Drums)..."
    juce::Array<juce::File> getFiles() const    { return written; }

    /// Called on the message thread when everything is written (empty) or something failed.
    std::function<void (const juce::String& error)> onFinished;

    /// Encodes a WAV (or any file JUCE reads) as a constant bit rate MP3. Blocks; checks
    /// cancel between chunks. progress gets 0..1.
    static bool encodeMp3 (const juce::File& source, const juce::File& mp3, int kbps,
                           const std::atomic<bool>& cancel, std::atomic<float>& progress,
                           juce::String& error);

private:
    struct Job
    {
        enum class Kind { render, mp3 } kind = Kind::render;
        juce::File file, source;     // source: the WAV an MP3 is encoded from
        juce::Array<te::Track*> stemTracks;
        double sampleRate = 48000.0;
        int bitDepth = 24;
        bool temporary = false;      // a render only made to encode from
        juce::String label;
    };

    Project& project;
    Options options;
    std::vector<Job> jobs;
    size_t current = 0;
    bool running = false;
    juce::Array<juce::File> written;
    std::shared_ptr<te::EditRenderer::Handle> render;
    std::thread encoder;
    std::atomic<bool> cancel { false };
    std::atomic<float> encodeProgress { 0.0f };

    void plan();
    void runNext();
    void jobDone (const juce::String& error);
    void finish (const juce::String& error);

    JUCE_DECLARE_WEAK_REFERENCEABLE (ExportPack)
    JUCE_DECLARE_NON_COPYABLE (ExportPack)
};

} // namespace tune

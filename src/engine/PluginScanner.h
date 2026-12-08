#pragma once

#include "TracktionIncludes.h"

namespace tune::scanner
{
/**
    Tune's out-of-process plugin scanner. It replaces Tracktion's so that a bad plugin can
    never take Tune down, or leave the scan stuck:

    - Each VST3 / AU file is examined in a helper process (another copy of Tune started with
      a special command line).
    - The helper never runs exit(): a plugin's static destructors don't get to run (Waves'
      finalisers touch WebKit off the main thread and crash). Tune ends the helper with a
      hard kill; if Tune goes away first, the helper notices on its own thread and _Exits.
      Crash signals in the helper end it quietly, so macOS shows no crash report for it.
    - A file gets `perFileTimeoutMs` to answer. A file that hangs or crashes the helper (twice,
      with a fresh helper the second time) is put on the blocked list, and the scan carries
      on with the next file.
*/

/// How long one plugin file may take before the helper is killed and the file blocked.
/// Generous: Waves' VST3 shell describes hundreds of plugins from one file.
inline constexpr int perFileTimeoutMs = 120 * 1000;

/// Call first thing at startup. Returns true when this process is a scanner helper: it then
/// serves scan requests from its message loop until the app that started it goes away, and
/// the caller must not start the normal app. `addFormats` adds formats beyond JUCE's
/// defaults (tests use it).
bool startHelperIfRequested (const juce::String& commandLine,
                             std::function<void (juce::AudioPluginFormatManager&)> addFormats = {});

/// The scanner, for a KnownPluginList. `onHelperUnavailable` is called (on the scan thread)
/// once if the helper process can't be started; those files are then skipped, not blocked.
class Scanner  : public juce::KnownPluginList::CustomScanner
{
public:
    explicit Scanner (int timeoutMs = perFileTimeoutMs, std::function<void()> onHelperUnavailable = {});
    ~Scanner() override;

    bool findPluginTypesFor (juce::AudioPluginFormat&, juce::OwnedArray<juce::PluginDescription>&,
                             const juce::String& fileOrIdentifier) override;
    void scanFinished() override;

    /// Thread safe: stops waiting for the current file and ends the helper.
    void cancel();

    /// True for formats scanned in the helper (VST3, AU v2, and the tests' format).
    static bool usesHelper (juce::AudioPluginFormat&, const juce::String& fileOrIdentifier);

private:
    class Helper;
    const int timeoutMs;
    std::function<void()> onHelperUnavailable;
    std::unique_ptr<Helper> helper;
    std::atomic<bool> cancelled { false };
    bool helperUnavailable = false;
    juce::CriticalSection helperLock;

    enum class Outcome { found, failed, cancelled, unavailable };
    Outcome scanInHelper (juce::AudioPluginFormat&, const juce::String&, juce::OwnedArray<juce::PluginDescription>&);
    void endHelper();
};

/// Installs a Scanner into the engine's plugin list (and its abortCurrentPluginScan).
void install (te::Engine&);

/// The command line switch that makes this app a scanner helper.
inline constexpr const char* helperCommandLineID = "TunePluginScan";

} // namespace tune::scanner

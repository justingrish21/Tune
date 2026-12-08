#include "TestHelpers.h"
#include "TestPluginFormat.h"
#include "engine/PluginScanner.h"
#include "engine/ProcessUtils.h"

#include <cstdlib>
#include <iostream>

using namespace tune;

namespace
{
    struct ScanSetup
    {
        explicit ScanSetup (int timeoutMs)
        {
            // The helpers (and the scanner) note what they do here; shown if a check fails.
           #if JUCE_WINDOWS
            _putenv_s ("TUNE_SCAN_HELPER_LOG", log.getFullPathName().toRawUTF8());
           #else
            setenv ("TUNE_SCAN_HELPER_LOG", log.getFullPathName().toRawUTF8(), 1);
           #endif
            log.deleteFile();

            auto s = std::make_unique<scanner::Scanner> (timeoutMs, [this] { helperUnavailable = true; });
            scannerPtr = s.get();
            list.setCustomScanner (std::move (s));
        }

        int scan (const juce::String& file)
        {
            juce::OwnedArray<juce::PluginDescription> found;
            list.scanAndAddFile (file, false, found, format);
            return found.size();
        }

        bool isBlocked (const juce::String& file) const     { return list.getBlacklistedFiles().contains (file); }

        ~ScanSetup()
        {
            list.setCustomScanner (nullptr); // ends the helper
            const auto text = log.loadFileAsString();
            log.deleteFile();

            std::cout << "Scanner log:\n" << text << std::endl;
        }

        test::TestPluginFormat format;
        juce::KnownPluginList list;
        juce::File log { juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("tune-scanner-test.log") };
        scanner::Scanner* scannerPtr = nullptr;
        std::atomic<bool> helperUnavailable { false };
    };
}

TEST_CASE ("The scanner describes plugins in a helper process", "[scanner]")
{
    ScanSetup s (30000);

    CHECK (s.scan ("good:Alpha") == 1);
    CHECK (s.scan ("good:Beta") == 1);
    CHECK_FALSE (s.helperUnavailable);
    REQUIRE (s.list.getNumTypes() == 2);
    CHECK (s.list.getTypes()[0].manufacturerName == "Tune Tests");
    CHECK (s.list.getBlacklistedFiles().isEmpty());
}

TEST_CASE ("A plugin that crashes the scanner is blocked and the scan goes on", "[scanner]")
{
    ScanSetup s (30000);

    CHECK (s.scan ("good:Before") == 1);
    CHECK (s.scan ("crash") == 0);
    CHECK (s.isBlocked ("crash"));

    // A fresh helper carries on.
    CHECK (s.scan ("good:After") == 1);
    CHECK_FALSE (s.isBlocked ("good:After"));
    CHECK (s.list.getNumTypes() == 2);
}

TEST_CASE ("A plugin that hangs the scanner times out, is blocked and the scan goes on", "[scanner]")
{
    ScanSetup s (2000);

    const auto start = juce::Time::getMillisecondCounter();
    CHECK (s.scan ("hang") == 0);
    const auto elapsed = juce::Time::getMillisecondCounter() - start;

    CHECK (s.isBlocked ("hang"));
    CHECK (elapsed >= 2000);
    CHECK (elapsed < 10000);

    CHECK (s.scan ("good:After") == 1);
    CHECK_FALSE (s.isBlocked ("good:After"));
}

TEST_CASE ("Cancelling a scan stops waiting at once and blocks nothing", "[scanner]")
{
    ScanSetup s (60000);
    std::atomic<int> found { -1 };

    juce::Thread::launch ([&] { found = s.scan ("hang"); });
    juce::Thread::sleep (1000);

    const auto start = juce::Time::getMillisecondCounter();
    s.scannerPtr->cancel();

    while (found < 0 && juce::Time::getMillisecondCounter() - start < 10000)
        juce::Thread::sleep (20);

    CHECK (found == 0);
    CHECK (juce::Time::getMillisecondCounter() - start < 3000);
    CHECK_FALSE (s.isBlocked ("hang"));

    // The next scan works again.
    s.list.scanFinished();
    CHECK (s.scan ("good:After") == 1);
}

TEST_CASE ("Process helpers", "[scanner]")
{
    CHECK (process::isRunning (process::currentID()));
    CHECK_FALSE (process::isRunning (0));

    // kill never takes down the calling process.
    process::kill (process::currentID());
    CHECK (process::isRunning (process::currentID()));
}

TEST_CASE ("A plugin that raises SIGTRAP is blocked quietly", "[scanner]")
{
    // Waves' WaveShell did this from its static destructors when the old scanner called exit().
    ScanSetup s (30000);

    CHECK (s.scan ("trap") == 0);
    CHECK (s.isBlocked ("trap"));
    CHECK (s.scan ("good:After") == 1);
}

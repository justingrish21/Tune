#include "TestHelpers.h"
#include "engine/CrashLog.h"

using namespace tune;

// The test executable crashes on purpose when started with this switch (see TestMain).
static constexpr const char* crashSwitch = "--tune-crash-test=";

namespace tune::test
{
    /// Called by TestMain in the child process: installs the crash log in `folder`, then crashes.
    [[noreturn]] void crashOnPurpose (const juce::File& folder)
    {
        crash::install (folder, "9.9.9");
        crash::setStateProvider ([] { return juce::String ("  Project: Crash Test\n"); });
        crash::noteAction ("Opening the window of Big Synth");

        volatile int* nowhere = nullptr;
        *nowhere = 1;
        std::abort();
    }
}

TEST_CASE ("A crash leaves a log, offered once at the next launch", "[crash]")
{
    test::TempFolder folder;

    juce::ChildProcess child;
    REQUIRE (child.start (juce::StringArray { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(),
                                              crashSwitch + folder.folder.getFullPathName() }, 0));
    REQUIRE (child.waitForProcessToFinish (60000));

    const auto log = folder.folder.getChildFile ("Crash.log");
    REQUIRE (log.existsAsFile());
    const auto text = log.loadFileAsString();

    CHECK (text.startsWith ("Tune 9.9.9 crash report"));
    CHECK (text.contains ("Opening the window of Big Synth"));
    CHECK (text.contains ("Backtrace"));
   #if JUCE_WINDOWS
    CHECK (text.containsIgnoreCase ("exception 0xc0000005"));
   #else
    CHECK (text.contains ("SIGSEGV"));
    CHECK (text.contains ("Fault address: 0x0"));
   #endif
   #if JUCE_MAC
    CHECK (text.contains ("Binary images"));
    CHECK (text.contains ("tune_tests"));
   #endif

    // The crashed session left its "Running" mark, so the next launch offers the report...
    CHECK (folder.folder.getChildFile ("Running").existsAsFile());
    auto report = crash::takeReportFromLastSession (folder.folder);
    REQUIRE (report.has_value());
    CHECK (report->text.contains ("Opening the window of Big Synth"));
    CHECK (report->file.existsAsFile());
    CHECK (report->file.getParentDirectory().getFileName() == "Crash Reports");

    // ...once.
    CHECK_FALSE (log.existsAsFile());
    CHECK_FALSE (folder.folder.getChildFile ("Running").existsAsFile());
    CHECK_FALSE (crash::takeReportFromLastSession (folder.folder).has_value());
}

TEST_CASE ("A clean exit offers no report", "[crash]")
{
    test::TempFolder folder;

    // A log written by a handler that fired without the session ending badly.
    folder.folder.getChildFile ("Crash.log").replaceWithText ("Tune 9.9.9 crash report\n");
    CHECK_FALSE (crash::takeReportFromLastSession (folder.folder).has_value());
    CHECK_FALSE (folder.folder.getChildFile ("Crash.log").existsAsFile());
}

TEST_CASE ("A log from before 0.4.1 is offered once", "[crash]")
{
    test::TempFolder folder;
    folder.folder.getChildFile ("Crash.log").replaceWithText ("7 Dec 2026 4:21:18pm  Tune 0.4.0\nCrashed\n");

    auto report = crash::takeReportFromLastSession (folder.folder);
    REQUIRE (report.has_value());
    CHECK (report->text.contains ("Tune 0.4.0"));
    CHECK_FALSE (crash::takeReportFromLastSession (folder.folder).has_value());
}

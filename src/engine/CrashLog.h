#pragma once

#include "TracktionIncludes.h"

namespace tune::crash
{
/**
    Crash logs.

    While Tune runs, a "Running" file in the settings folder marks the session; a clean quit
    deletes it. If Tune crashes, a handler writes Crash.log: the signal or exception, the
    faulting address, a backtrace, the binaries loaded (plugins included) and what Tune was
    doing (project, channels and plugins, the last actions). The handler only uses
    async-signal-safe calls on the Mac, from text prepared beforehand, and then lets the
    crash carry on so macOS writes its own report too.

    At the next launch, if the last session didn't end cleanly, the log (with the macOS
    report attached, when there is one) is archived under "Crash Reports" and returned by
    takeReportFromLastSession, for the app to show (see app/CrashReporter.h).
*/

struct Report
{
    juce::String text;
    juce::File file;    ///< the archived copy
};

/// Call once at launch, before install(): the report of the last session, if it crashed.
std::optional<Report> takeReportFromLastSession (const juce::File& settingsFolder);

/// Installs the crash handlers and marks this session as running.
void install (const juce::File& settingsFolder, const juce::String& appVersion);

/// Call at the very end of a clean quit.
void markCleanExit();

/// Asked every couple of seconds (message thread) for a description of what Tune is doing,
/// which goes into a crash log.
void setStateProvider (std::function<juce::String()>);

/// Records a user action (message thread); the last few go into a crash log.
void noteAction (const juce::String&);

} // namespace tune::crash

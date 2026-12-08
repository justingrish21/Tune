#include "CrashLog.h"

#include <csignal>
#include <exception>

#if JUCE_MAC || JUCE_LINUX
 #include <execinfo.h>
 #include <fcntl.h>
 #include <pthread.h>
 #include <unistd.h>
 #include <sys/ucontext.h>
 #include <ctime>
#endif

#if JUCE_MAC
 #include <mach-o/dyld.h>
#endif

namespace tune::crash
{
namespace
{
    constexpr const char* runningFileName = "Running";
    constexpr const char* logFileName = "Crash.log";
    constexpr const char* archiveFolderName = "Crash Reports";
    constexpr int maxArchivedReports = 10;
    constexpr int maxRecentActions = 25;

    juce::File settingsFolder;

    //==============================================================================
    // Everything the crash handler writes is prepared ahead of time in fixed buffers, so
    // the handler itself doesn't allocate or take locks.
    struct TextBuffer
    {
        char text[32768] {};
        size_t length = 0;

        void set (const juce::String& s)
        {
            const auto utf8 = s.toRawUTF8();
            length = juce::jmin (std::strlen (utf8), sizeof (text) - 1);
            std::memcpy (text, utf8, length);
            text[length] = 0;
        }
    };

    TextBuffer header, contextBuffers[2], exceptionReason;
    std::atomic<int> currentContext { 0 };
    char logPath[4096] {};
    std::time_t launchTime = 0;

    juce::String latestState;
    juce::StringArray recentActions;
    std::function<juce::String()> stateProvider;

    void rebuildContext()
    {
        juce::String s;
        s << "What Tune was doing:\n" << (latestState.isNotEmpty() ? latestState : juce::String ("(nothing recorded)\n"))
          << "\nLast actions (oldest first):\n";

        if (recentActions.isEmpty())
            s << "  (none)\n";

        for (auto& a : recentActions)
            s << "  " << a << "\n";

        const int next = 1 - currentContext.load();
        contextBuffers[next].set (s);
        currentContext = next;
    }

    /// Polls the state provider every couple of seconds.
    struct StatePoller  : private juce::Timer
    {
        StatePoller()   { startTimer (2000); }

        void timerCallback() override
        {
            if (stateProvider == nullptr)
                return;

            auto s = stateProvider();

            if (s != latestState)
            {
                latestState = s;
                rebuildContext();
            }
        }
    };

    std::unique_ptr<StatePoller> poller;

   #if JUCE_MAC || JUCE_LINUX
    //==============================================================================
    // Async-signal-safe output helpers.
    void put (int fd, const char* s, size_t n)
    {
        while (n > 0)
        {
            const auto written = ::write (fd, s, n);

            if (written <= 0)
                return;

            s += written;
            n -= static_cast<size_t> (written);
        }
    }

    void put (int fd, const char* s)    { put (fd, s, std::strlen (s)); }

    void putNumber (int fd, unsigned long long value, int base)
    {
        char buf[32];
        int i = 31;
        buf[i] = 0;

        do
        {
            const auto digit = static_cast<int> (value % static_cast<unsigned long long> (base));
            buf[--i] = static_cast<char> (digit < 10 ? '0' + digit : 'a' + digit - 10);
            value /= static_cast<unsigned long long> (base);
        }
        while (value != 0 && i > 0);

        if (base == 16)
            put (fd, "0x");

        put (fd, buf + i);
    }

    const char* signalName (int sig)
    {
        switch (sig)
        {
            case SIGSEGV:   return "SIGSEGV (bad memory access)";
            case SIGBUS:    return "SIGBUS (bad memory access)";
            case SIGILL:    return "SIGILL (illegal instruction)";
            case SIGFPE:    return "SIGFPE (arithmetic error)";
            case SIGABRT:   return "SIGABRT (abort)";
            case SIGTRAP:   return "SIGTRAP (trap / failed check)";
            default:        return "signal";
        }
    }

    constexpr int crashSignals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP };
    std::atomic<bool> handlingCrash { false };

    void writeCrashLog (int sig, siginfo_t* info, void* context)
    {
        const int fd = ::open (logPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);

        if (fd < 0)
            return;

        put (fd, header.text, header.length);

        const auto now = std::time (nullptr);
        put (fd, "Crashed after ");
        putNumber (fd, static_cast<unsigned long long> (now - launchTime), 10);
        put (fd, " s (Unix time ");
        putNumber (fd, static_cast<unsigned long long> (now), 10);
        put (fd, ")\n\nSignal: ");
        put (fd, signalName (sig));

        if (info != nullptr && sig != SIGABRT)
        {
            put (fd, "\nFault address: ");
            putNumber (fd, reinterpret_cast<unsigned long long> (info->si_addr), 16);
            put (fd, "\nCode: ");
            putNumber (fd, static_cast<unsigned long long> (info->si_code), 10);
        }

       #if JUCE_MAC && defined (__x86_64__)
        if (auto* uc = static_cast<ucontext_t*> (context); uc != nullptr && uc->uc_mcontext != nullptr)
        {
            put (fd, "\nInstruction: ");
            putNumber (fd, static_cast<unsigned long long> (uc->uc_mcontext->__ss.__rip), 16);
        }
       #elif JUCE_MAC && defined (__arm64__)
        if (auto* uc = static_cast<ucontext_t*> (context); uc != nullptr && uc->uc_mcontext != nullptr)
        {
            put (fd, "\nInstruction: ");
            putNumber (fd, static_cast<unsigned long long> (__darwin_arm_thread_state64_get_pc (uc->uc_mcontext->__ss)), 16);
        }
       #else
        juce::ignoreUnused (context);
       #endif

        if (exceptionReason.length > 0)
        {
            put (fd, "\nReason: ");
            put (fd, exceptionReason.text, exceptionReason.length);
        }

        put (fd, "\nThread: ");
       #if JUCE_MAC
        put (fd, pthread_main_np() != 0 ? "main (message thread)" : "other");
       #endif
        char threadName[128] {};

        if (pthread_getname_np (pthread_self(), threadName, sizeof (threadName)) == 0 && threadName[0] != 0)
        {
            put (fd, " \"");
            put (fd, threadName);
            put (fd, "\"");
        }

        put (fd, "\n\n");
        const auto& ctx = contextBuffers[currentContext.load()];
        put (fd, ctx.text, ctx.length);

        put (fd, "\nBacktrace of the crashed thread:\n");
        void* frames[128];
        const int numFrames = ::backtrace (frames, 128);
        ::backtrace_symbols_fd (frames, numFrames, fd);

       #if JUCE_MAC
        // Load addresses, for symbolicating the backtrace with atos. System libraries are left
        // out; they are named in the backtrace already.
        put (fd, "\nBinary images (load address, path):\n");

        for (uint32_t i = 0; i < _dyld_image_count(); ++i)
        {
            const char* name = _dyld_get_image_name (i);

            if (name == nullptr || std::strncmp (name, "/System/", 8) == 0 || std::strncmp (name, "/usr/lib/", 9) == 0)
                continue;

            putNumber (fd, reinterpret_cast<unsigned long long> (_dyld_get_image_header (i)), 16);
            put (fd, "  ");
            put (fd, name);
            put (fd, "\n");
        }
       #endif

        ::close (fd);
    }

    void handleSignal (int sig, siginfo_t* info, void* context)
    {
        if (! handlingCrash.exchange (true))
            writeCrashLog (sig, info, context);

        // Let the crash carry on as if there were no handler, so macOS writes its report.
        ::signal (sig, SIG_DFL);
        ::raise (sig);
    }

    void installSignalHandlers()
    {
        // Room to run the handler even when the crash is a stack overflow.
        static std::vector<char> alternateStack (static_cast<size_t> (SIGSTKSZ) * 8);
        stack_t ss {};
        ss.ss_sp = alternateStack.data();
        ss.ss_size = alternateStack.size();
        ::sigaltstack (&ss, nullptr);

        struct sigaction sa {};
        sa.sa_sigaction = handleSignal;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigemptyset (&sa.sa_mask);

        for (auto sig : crashSignals)
            ::sigaction (sig, &sa, nullptr);
    }
   #else
    //==============================================================================
    void writeCrashLog (const juce::String& what)
    {
        juce::String s (header.text);
        s << "Crashed after " << (std::time (nullptr) - launchTime) << " s\n\n" << what << "\n";

        if (exceptionReason.length > 0)
            s << "Reason: " << exceptionReason.text << "\n";

        const auto& ctx = contextBuffers[currentContext.load()];
        s << "\n" << juce::String::fromUTF8 (ctx.text, static_cast<int> (ctx.length))
          << "\nBacktrace of the crashed thread:\n" << juce::SystemStats::getStackBacktrace();

        juce::File (juce::CharPointer_UTF8 (logPath)).replaceWithText (s);
    }

    void installSignalHandlers()
    {
        juce::SystemStats::setApplicationCrashHandler ([] (void* info)
        {
            juce::String what ("Crashed");

            // info is an EXCEPTION_POINTERS*; its first member points at the EXCEPTION_RECORD,
            // whose first two members are the exception code and flags.
            if (auto** record = static_cast<juce::uint32**> (info); record != nullptr && *record != nullptr)
                what << ": exception 0x" << juce::String::toHexString (static_cast<juce::int64> (**record));

            writeCrashLog (what);
        });

        std::signal (SIGABRT, [] (int) { writeCrashLog ("abort() was called"); });
    }
   #endif

    //==============================================================================
    juce::File findSystemCrashReport (juce::Time since)
    {
       #if JUCE_MAC
        auto folder = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                        .getChildFile ("Library/Logs/DiagnosticReports");
        juce::File newest;

        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "Tune*.ips", juce::File::findFiles))
        {
            const auto f = entry.getFile();

            if (f.getLastModificationTime() >= since
                 && (newest == juce::File() || f.getLastModificationTime() > newest.getLastModificationTime()))
                newest = f;
        }

        return newest;
       #else
        juce::ignoreUnused (since);
        return {};
       #endif
    }

    void pruneArchive (const juce::File& folder)
    {
        auto files = folder.findChildFiles (juce::File::findFiles, false, "Tune crash *.txt");

        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
        {
            return a.getLastModificationTime() > b.getLastModificationTime();
        });

        for (int i = maxArchivedReports; i < files.size(); ++i)
            files.getReference (i).deleteFile();
    }

}

//==============================================================================
std::optional<Report> takeReportFromLastSession (const juce::File& folder)
{
    const auto runningFile = folder.getChildFile (runningFileName);
    const auto log = folder.getChildFile (logFileName);
    bool crashed = runningFile.existsAsFile();
    auto launchedAt = juce::Time (runningFile.loadFileAsString().getLargeIntValue());

    // Versions before 0.4.1 left only a Crash.log (starting with the date, not "Tune").
    if (! crashed && log.existsAsFile() && ! log.loadFileAsString().startsWith ("Tune "))
    {
        crashed = true;
        launchedAt = log.getLastModificationTime() - juce::RelativeTime::hours (12);
    }

    if (! crashed)
    {
        log.deleteFile(); // a log from a crash handler that fired without a crash (a plugin's own handling)
        return {};
    }

    runningFile.deleteFile();

    juce::String text;
    auto crashTime = juce::Time::getCurrentTime();

    if (log.existsAsFile())
    {
        text = log.loadFileAsString();
        crashTime = log.getLastModificationTime();
        log.deleteFile();
    }

    if (auto systemReport = findSystemCrashReport (launchedAt - juce::RelativeTime::minutes (1)); systemReport.existsAsFile())
    {
        if (text.isEmpty())
            crashTime = systemReport.getLastModificationTime();

        text << (text.isNotEmpty() ? "\n\n" : "") << "======== macOS crash report (" << systemReport.getFileName() << ") ========\n"
             << systemReport.loadFileAsString();
    }

    if (text.isEmpty())
        return {};

    auto archive = folder.getChildFile (archiveFolderName);
    archive.createDirectory();
    auto file = archive.getChildFile ("Tune crash " + crashTime.formatted ("%Y-%m-%d %H-%M-%S") + ".txt");
    file.replaceWithText (text);
    pruneArchive (archive);

    return Report { text, file };
}

void install (const juce::File& folder, const juce::String& appVersion)
{
    settingsFolder = folder;
    launchTime = std::time (nullptr);

    const auto logFile = folder.getChildFile (logFileName);
    const auto path = logFile.getFullPathName().toRawUTF8();
    juce::CharPointer_UTF8 (logPath).writeWithDestByteLimit (juce::CharPointer_UTF8 (path), sizeof (logPath));

    folder.getChildFile (runningFileName).replaceWithText (juce::String (juce::Time::currentTimeMillis()));

    juce::String h;
    h << "Tune " << appVersion << " crash report\n"
      << juce::SystemStats::getOperatingSystemName() << ", " << juce::SystemStats::getCpuModel().trim()
      << ", " << juce::SystemStats::getNumCpus() << " cores, "
      << juce::SystemStats::getMemorySizeInMegabytes() << " MB RAM\n"
      << "Launched " << juce::Time::getCurrentTime().toString (true, true) << "\n";
    header.set (h);
    rebuildContext();

    std::set_terminate ([]
    {
        juce::String reason ("unhandled C++ exception");

        if (auto e = std::current_exception())
        {
            try                                 { std::rethrow_exception (e); }
            catch (const std::exception& ex)    { reason << ": " << ex.what(); }
            catch (...)                         {}
        }

        exceptionReason.set (reason);
        std::abort();
    });

    installSignalHandlers();
    poller = std::make_unique<StatePoller>();
}

void markCleanExit()
{
    poller.reset();
    stateProvider = nullptr;

    if (settingsFolder != juce::File())
        settingsFolder.getChildFile (runningFileName).deleteFile();
}

void setStateProvider (std::function<juce::String()> provider)
{
    stateProvider = std::move (provider);
}

void noteAction (const juce::String& action)
{
    recentActions.add (juce::Time::getCurrentTime().toString (false, true, true, true) + "  " + action);

    while (recentActions.size() > maxRecentActions)
        recentActions.remove (0);

    rebuildContext();
}

} // namespace tune::crash

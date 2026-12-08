#include "PluginScanner.h"
#include "ProcessUtils.h"

#include <csignal>
#include <cstdlib>

namespace tune::scanner
{
namespace
{
    juce::MemoryBlock encode (const juce::XmlElement& xml)
    {
        juce::MemoryOutputStream out;
        xml.writeTo (out, juce::XmlElement::TextFormat().withoutHeader().singleLine());
        return out.getMemoryBlock();
    }

    juce::String commandLinePrefix()
    {
        return "--" + juce::String (helperCommandLineID) + ":";
    }

    /** Diagnostics: with TUNE_SCAN_HELPER_LOG set to a file path, the helper notes what it
        does there (the scanner tests use this to show why a helper went away). */
    void helperLog (const juce::String& message)
    {
        static const juce::String path = juce::SystemStats::getEnvironmentVariable ("TUNE_SCAN_HELPER_LOG", {});

        if (path.isNotEmpty())
            juce::File (path).appendText (juce::String (process::currentID()) + " "
                                          + juce::String (juce::Time::getMillisecondCounter()) + " "
                                          + message + "\n");
    }

    //==============================================================================
    /** The helper process's side. Scan requests run on its message thread, as plugin
        formats expect (AudioUnits need the main thread). Everything that ends the helper
        runs on other threads, so a plugin that hangs the message thread can't keep it alive.
    */
    class HelperProcess  : public juce::ChildProcessWorker,
                           private juce::AsyncUpdater,
                           private juce::Thread
    {
    public:
        explicit HelperProcess (std::function<void (juce::AudioPluginFormatManager&)> addFormats)
            : juce::Thread ("Tune scan watchdog")
        {
            juce::addDefaultFormatsToManager (formats);

            if (addFormats)
                addFormats (formats);
        }

        // Called on the message thread once the connection drops (Tune quit or ended the scan).
        void handleConnectionLost() override
        {
            helperLog ("connection lost");
            process::quitImmediately (0);
        }

        // IPC thread.
        void handleMessageFromCoordinator (const juce::MemoryBlock& mb) override
        {
            auto xml = juce::parseXML (mb.toString());

            if (xml == nullptr)
                return;

            helperLog ("received " + xml->getTagName());

            if (xml->hasTagName ("HELLO"))
            {
                parentID = xml->getIntAttribute ("pid");
                startThread (juce::Thread::Priority::low);

                juce::XmlElement reply ("HELLO");
                reply.setAttribute ("pid", process::currentID());
                sendMessageToCoordinator (encode (reply));
                return;
            }

            pending.add (xml.release());
            triggerAsyncUpdate();
        }

    private:
        juce::AudioPluginFormatManager formats;
        juce::OwnedArray<juce::XmlElement, juce::CriticalSection> pending;
        std::atomic<int> parentID { 0 };

        // Ends the helper if Tune has gone, even while a plugin blocks the message thread.
        void run() override
        {
            while (! threadShouldExit())
            {
                if (! process::isRunning (parentID))
                {
                    helperLog ("Tune has gone");
                    process::quitImmediately (0);
                }

                wait (1000);
            }
        }

        void handleAsyncUpdate() override
        {
            while (pending.size() > 0)
                if (std::unique_ptr<juce::XmlElement> xml (pending.removeAndReturn (0)); xml != nullptr)
                    handleRequest (*xml);
        }

        void handleRequest (const juce::XmlElement& request)
        {
            if (! request.hasTagName ("SCAN"))
                return;

            juce::XmlElement result ("FOUND");
            result.setAttribute ("id", request.getIntAttribute ("id"));

            const auto formatName = request.getStringAttribute ("format");
            const auto file = request.getStringAttribute ("file");
            helperLog ("scanning " + formatName + " " + file);

            for (auto* format : formats.getFormats())
            {
                if (format->getName() == formatName)
                {
                    juce::OwnedArray<juce::PluginDescription> found;
                    format->findAllTypesForFile (found, file);

                    for (auto* d : found)
                        result.addChildElement (d->createXml().release());

                    break;
                }
            }

            const bool sent = sendMessageToCoordinator (encode (result));
            helperLog ("found " + juce::String (result.getNumChildElements()) + (sent ? ", sent" : ", couldn't send"));
        }
    };
}

//==============================================================================
bool startHelperIfRequested (const juce::String& commandLine,
                             std::function<void (juce::AudioPluginFormatManager&)> addFormats)
{
    if (! commandLine.contains (commandLinePrefix()))
        return false;

    auto helper = std::make_unique<HelperProcess> (std::move (addFormats));

    helperLog ("started");

    if (! helper->initialiseFromCommandLine (commandLine, helperCommandLineID))
    {
        helperLog ("couldn't connect");
        return false;
    }

    // A plugin that crashes the helper ends it quietly: the scanner sees the connection
    // drop and blocks the file. No crash report, no exit handlers.
    juce::SystemStats::setApplicationCrashHandler ([] (void* info)
    {
        helperLog ("crashed (" + juce::String ((juce::pointer_sized_int) info) + ")");
        process::quitImmediately (1);
    });

   #if ! JUCE_WINDOWS
    // JUCE's handler leaves out SIGTRAP, which is what a failed check in a plugin (or WebKit)
    // raises.
    std::signal (SIGTRAP, [] (int) { process::quitImmediately (1); });
   #endif

    std::atexit ([] { helperLog ("exiting normally"); });

    // Not hiding the helper's Dock icon: turning a running app into a UI element
    // (Process::setDockIconVisible) looked to stop its run loop on the Mac, so the helper quit
    // before scanning anything.

    helper.release(); // lives until the process ends
    helperLog ("connected");
    return true;
}

//==============================================================================
/** Tune's side of one helper process. Destroying it kills the process. */
class Scanner::Helper  : private juce::ChildProcessCoordinator
{
public:
    enum class Result { found, crashed, timedOut, cancelled };

    ~Helper() override
    {
        // Disconnect while the helper can still read the goodbye (after a crash this waits for
        // the pipe's timeout), then make sure it's gone.
        killWorkerProcess();
        process::kill (helperID.load());
    }

    bool launch()
    {
        if (! launchWorkerProcess (juce::File::getSpecialLocation (juce::File::currentExecutableFile),
                                   helperCommandLineID, 0, 0))
            return false;

        juce::XmlElement hello ("HELLO");
        hello.setAttribute ("pid", process::currentID());

        if (! sendMessageToWorker (encode (hello)))
            return false;

        // A cold start of the app (first launch, Gatekeeper checks) can take a while.
        const bool ok = helloArrived.wait (30000) && helperID > 0;
        helperLog ("scanner: launched helper " + juce::String (helperID.load()) + (ok ? "" : ", no reply"));
        return ok;
    }

    Result scan (const juce::String& formatName, const juce::String& file,
                 juce::OwnedArray<juce::PluginDescription>& results,
                 int timeoutMs, const std::atomic<bool>& cancelled)
    {
        const int id = ++lastRequest;

        {
            const juce::ScopedLock sl (lock);
            reply.reset();
            expectedID = id;
        }

        replyArrived.reset();

        juce::XmlElement request ("SCAN");
        request.setAttribute ("id", id);
        request.setAttribute ("format", formatName);
        request.setAttribute ("file", file);

        if (lost || ! sendMessageToWorker (encode (request)))
            return Result::crashed;

        const auto start = juce::Time::getMillisecondCounter();

        for (;;)
        {
            replyArrived.wait (100);

            {
                const juce::ScopedLock sl (lock);

                if (reply != nullptr)
                {
                    for (auto* e : reply->getChildIterator())
                    {
                        juce::PluginDescription d;

                        if (d.loadFromXml (*e))
                        {
                            d.lastInfoUpdateTime = juce::Time::getCurrentTime();
                            results.add (new juce::PluginDescription (d));
                        }
                    }

                    return Result::found;
                }
            }

            // A crashed helper is noticed at once, not when its pings stop (8 seconds).
            if (lost || ! process::isRunning (helperID))
                return Result::crashed;

            if (cancelled)
                return Result::cancelled;

            if (juce::Time::getMillisecondCounter() - start > static_cast<juce::uint32> (timeoutMs))
            {
                helperLog ("scanner: timed out scanning " + file);
                return Result::timedOut;
            }
        }
    }

private:
    juce::CriticalSection lock;
    std::unique_ptr<juce::XmlElement> reply;
    int expectedID = 0, lastRequest = 0;
    juce::WaitableEvent helloArrived, replyArrived;
    std::atomic<int> helperID { 0 };
    std::atomic<bool> lost { false };

    // IPC thread.
    void handleMessageFromWorker (const juce::MemoryBlock& mb) override
    {
        auto xml = juce::parseXML (mb.toString());

        if (xml == nullptr)
            return;

        if (xml->hasTagName ("HELLO"))
        {
            helperID = xml->getIntAttribute ("pid");
            helloArrived.signal();
            return;
        }

        if (xml->hasTagName ("FOUND"))
        {
            const juce::ScopedLock sl (lock);

            if (xml->getIntAttribute ("id") == expectedID)
            {
                reply = std::move (xml);
                replyArrived.signal();
            }
        }
    }

    void handleConnectionLost() override
    {
        helperLog ("scanner: connection to helper " + juce::String (helperID.load()) + " lost");
        lost = true;
        replyArrived.signal();
        helloArrived.signal();
    }
};

//==============================================================================
Scanner::Scanner (int timeout, std::function<void()> onUnavailable)
    : timeoutMs (timeout), onHelperUnavailable (std::move (onUnavailable))
{
}

Scanner::~Scanner()
{
    endHelper();
}

bool Scanner::usesHelper (juce::AudioPluginFormat& format, const juce::String& fileOrIdentifier)
{
    const auto name = format.getName();

    // AUv3s need an unblocked message thread to be created, so they're described in this
    // process (on the scan thread). The OS runs them out of process anyway.
    if (name.containsIgnoreCase ("AudioUnit"))
    {
        juce::PluginDescription desc;
        desc.fileOrIdentifier = fileOrIdentifier;
        return ! format.requiresUnblockedMessageThreadDuringCreation (desc);
    }

    return name.containsIgnoreCase ("VST") || name.containsIgnoreCase ("LADSPA") || name.startsWith ("TuneTest");
}

bool Scanner::findPluginTypesFor (juce::AudioPluginFormat& format,
                                  juce::OwnedArray<juce::PluginDescription>& result,
                                  const juce::String& fileOrIdentifier)
{
    if (! usesHelper (format, fileOrIdentifier))
    {
        format.findAllTypesForFile (result, fileOrIdentifier);
        return true;
    }

    // Returning false puts the file on the blocked list; a cancelled scan or a missing
    // helper must not do that.
    return scanInHelper (format, fileOrIdentifier, result) != Outcome::failed;
}

Scanner::Outcome Scanner::scanInHelper (juce::AudioPluginFormat& format, const juce::String& file,
                                        juce::OwnedArray<juce::PluginDescription>& result)
{
    // A crash gets a second try with a fresh helper, in case an earlier plugin left the
    // helper broken. A hang doesn't: it would cost another full timeout.
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (cancelled)
            return Outcome::cancelled;

        if (helper == nullptr)
        {
            if (helperUnavailable)
                return Outcome::unavailable;

            auto h = std::make_unique<Helper>();

            if (! h->launch())
            {
                helperUnavailable = true;

                if (onHelperUnavailable)
                    onHelperUnavailable();

                return Outcome::unavailable;
            }

            const juce::ScopedLock sl (helperLock);
            helper = std::move (h);
        }

        juce::OwnedArray<juce::PluginDescription> found;
        const auto r = helper->scan (format.getName(), file, found, timeoutMs, cancelled);

        if (r == Helper::Result::found)
        {
            result.addCopiesOf (found);
            return Outcome::found;
        }

        endHelper();

        if (r == Helper::Result::cancelled)
            return Outcome::cancelled;

        if (r == Helper::Result::timedOut)
            break;
    }

    return Outcome::failed;
}

void Scanner::endHelper()
{
    std::unique_ptr<Helper> h;

    {
        const juce::ScopedLock sl (helperLock);
        h = std::move (helper);
    }
}

void Scanner::scanFinished()
{
    endHelper();
    cancelled = false;
    helperUnavailable = false;
}

void Scanner::cancel()
{
    cancelled = true;
}

//==============================================================================
void install (te::Engine& engine)
{
    auto scanner = std::make_unique<Scanner> (perFileTimeoutMs, [&engine]
    {
        juce::MessageManager::callAsync ([&engine]
        {
            engine.getUIBehaviour().showWarningAlert ("Plugin scanning",
                "Tune couldn't start its plugin scanner, so plugins weren't scanned.\n\n"
                "If a virus checker or firewall is running, allow Tune and scan again.");
        });
    });

    auto& pm = engine.getPluginManager();
    pm.abortCurrentPluginScan = [s = scanner.get()] { s->cancel(); };
    pm.knownPluginList.setCustomScanner (std::move (scanner));
}

} // namespace tune::scanner

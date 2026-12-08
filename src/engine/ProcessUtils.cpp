#include "ProcessUtils.h"

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#else
 #include <cerrno>
 #include <csignal>
 #include <unistd.h>
#endif

namespace tune::process
{
int currentID()
{
   #if defined (_WIN32)
    return static_cast<int> (GetCurrentProcessId());
   #else
    return static_cast<int> (getpid());
   #endif
}

bool isRunning (int pid)
{
    if (pid <= 0)
        return false;

   #if defined (_WIN32)
    auto h = OpenProcess (SYNCHRONIZE, FALSE, static_cast<DWORD> (pid));

    if (h == nullptr)
        return false;

    const auto running = WaitForSingleObject (h, 0) == WAIT_TIMEOUT;
    CloseHandle (h);
    return running;
   #else
    return ::kill (static_cast<pid_t> (pid), 0) == 0 || errno == EPERM;
   #endif
}

void kill (int pid)
{
    if (pid <= 0 || pid == currentID())
        return;

   #if defined (_WIN32)
    if (auto h = OpenProcess (PROCESS_TERMINATE | SYNCHRONIZE, FALSE, static_cast<DWORD> (pid)))
    {
        TerminateProcess (h, 1);
        WaitForSingleObject (h, 2000);
        CloseHandle (h);
    }
   #else
    ::kill (static_cast<pid_t> (pid), SIGKILL);
   #endif
}

void quitImmediately (int exitCode)
{
    std::_Exit (exitCode);
}

} // namespace tune::process

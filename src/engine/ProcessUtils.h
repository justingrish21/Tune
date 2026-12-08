#pragma once

#include <cstdlib>

namespace tune::process
{
/// This process's ID.
int currentID();

/// True while the process with this ID exists.
bool isRunning (int pid);

/// Ends a process at once (SIGKILL / TerminateProcess). Its exit handlers and static
/// destructors don't run. Never kills this process.
void kill (int pid);

/// Ends this process at once with std::_Exit: no atexit handlers, no static destructors.
[[noreturn]] void quitImmediately (int exitCode);

} // namespace tune::process

#pragma once

#include "engine/CrashLog.h"

namespace tune::crash
{
/// The "Tune quit unexpectedly" window, with a button that copies the report. onClose runs
/// when it is dismissed.
void showReport (const Report&, std::function<void()> onClose);

} // namespace tune::crash

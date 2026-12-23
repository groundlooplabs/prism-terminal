// SPDX-License-Identifier: MIT
// Prism app — crash handling (T7.3): async-signal-safe fatal signal log with
// backtrace to stderr and $XDG_STATE_HOME/prism/crash.log.
#pragma once

#include <QString>

namespace prism::app {

/// Default crash log: $XDG_STATE_HOME/prism/crash.log or
/// ~/.local/state/prism/crash.log.
QString crash_log_path();

/// Install handlers for SIGSEGV/SIGABRT/SIGBUS/SIGFPE/SIGILL. They append a
/// crash header + backtrace (both stderr and the log file) and re-raise the
/// signal with the default disposition. `log_path` defaults to crash_log_path().
void install_crash_handler(const QString& log_path = QString());

}  // namespace prism::app

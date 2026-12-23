// SPDX-License-Identifier: MIT
// Prism app — structured Qt message logging with --log-level filtering (T7.3).
#pragma once

#include <QString>

#include <functional>
#include <optional>

namespace prism::app {

enum class LogLevel {
  Trace = 0,
  Debug = 1,
  Info = 2,
  Warning = 3,
  Error = 4,
  Critical = 5,
  Off = 6,
};

enum class LogSeverity {
  Trace = 0,
  Debug = 1,
  Info = 2,
  Warning = 3,
  Critical = 4,
};

std::optional<LogLevel> parse_log_level(const QString& text);
QString log_level_name(LogLevel level);
LogLevel current_log_level();
bool log_severity_enabled(LogSeverity severity);

/// Install the Qt message handler. `level` empty = $PRISM_LOG_LEVEL or "info".
/// Returns the effective level.
LogLevel install_logging(const QString& level = QString());
void uninstall_logging();

using LogSink = std::function<void(LogLevel severity, const QString& category,
                                  const QString& message)>;
/// Route formatted messages to `sink` instead of stderr (unit tests). Pass
/// empty to restore stderr. Filtering still uses current_log_level().
void set_log_sink_for_test(LogSink sink);
void set_log_level_for_test(LogLevel level);

}  // namespace prism::app

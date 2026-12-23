// SPDX-License-Identifier: MIT
#include "prism/app/logging.hpp"

#include <QDateTime>

#include <atomic>
#include <cstdio>
#include <mutex>

namespace prism::app {

namespace {

std::atomic<int> g_level{static_cast<int>(LogLevel::Info)};
std::atomic<bool> g_installed{false};
std::mutex g_sink_mutex;
LogSink g_sink;

// Filtering rank: lower = more verbose; LogLevel::Off is handled separately.
int filter_rank(LogSeverity s) {
  switch (s) {
    case LogSeverity::Trace: return static_cast<int>(LogLevel::Trace);
    case LogSeverity::Debug: return static_cast<int>(LogLevel::Debug);
    case LogSeverity::Info: return static_cast<int>(LogLevel::Info);
    case LogSeverity::Warning: return static_cast<int>(LogLevel::Warning);
    case LogSeverity::Critical: return static_cast<int>(LogLevel::Critical);
  }
  return static_cast<int>(LogLevel::Info);
}

LogSeverity severity_of(QtMsgType type) {
  switch (type) {
    case QtDebugMsg: return LogSeverity::Debug;
    case QtInfoMsg: return LogSeverity::Info;
    case QtWarningMsg: return LogSeverity::Warning;
    case QtCriticalMsg: return LogSeverity::Critical;
    case QtFatalMsg: return LogSeverity::Critical;
  }
  return LogSeverity::Info;
}

const char* severity_label(LogSeverity s) {
  switch (s) {
    case LogSeverity::Trace: return "TRACE";
    case LogSeverity::Debug: return "DEBUG";
    case LogSeverity::Info: return "INFO";
    case LogSeverity::Warning: return "WARN";
    case LogSeverity::Critical: return "CRIT";
  }
  return "INFO";
}

void message_handler(QtMsgType type, const QMessageLogContext& context, const QString& message) {
  const LogSeverity sev = severity_of(type);
  const bool fatal = type == QtFatalMsg;
  const LogLevel level = static_cast<LogLevel>(g_level.load(std::memory_order_relaxed));
  if (!fatal && !log_severity_enabled(sev)) return;

  const QString category = context.category != nullptr ? QString::fromUtf8(context.category)
                                                       : QStringLiteral("default");
  LogSink sink;
  {
    std::lock_guard<std::mutex> lock(g_sink_mutex);
    sink = g_sink;
  }
  if (sink) {
    sink(static_cast<LogLevel>(filter_rank(sev)), category, message);
  } else {
    const QByteArray ts = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toUtf8();
    const QByteArray cat = category.toUtf8();
    const QByteArray msg = message.toUtf8();
    std::fprintf(stderr, "%s %-5s [%s] %s\n", ts.constData(), severity_label(sev),
                 cat.constData(), msg.constData());
    std::fflush(stderr);
  }
  if (fatal) std::abort();
  (void)level;
}

}  // namespace

std::optional<LogLevel> parse_log_level(const QString& text) {
  const QString t = text.trimmed().toLower();
  if (t == QLatin1String("trace")) return LogLevel::Trace;
  if (t == QLatin1String("debug")) return LogLevel::Debug;
  if (t == QLatin1String("info")) return LogLevel::Info;
  if (t == QLatin1String("warning") || t == QLatin1String("warn")) return LogLevel::Warning;
  if (t == QLatin1String("error")) return LogLevel::Error;
  if (t == QLatin1String("critical")) return LogLevel::Critical;
  if (t == QLatin1String("off")) return LogLevel::Off;
  return std::nullopt;
}

QString log_level_name(LogLevel level) {
  switch (level) {
    case LogLevel::Trace: return QStringLiteral("trace");
    case LogLevel::Debug: return QStringLiteral("debug");
    case LogLevel::Info: return QStringLiteral("info");
    case LogLevel::Warning: return QStringLiteral("warning");
    case LogLevel::Error: return QStringLiteral("error");
    case LogLevel::Critical: return QStringLiteral("critical");
    case LogLevel::Off: return QStringLiteral("off");
  }
  return QStringLiteral("info");
}

LogLevel current_log_level() { return static_cast<LogLevel>(g_level.load()); }

bool log_severity_enabled(LogSeverity severity) {
  const LogLevel level = current_log_level();
  if (level == LogLevel::Off) return false;
  return filter_rank(severity) >= static_cast<int>(level);
}

LogLevel install_logging(const QString& level) {
  QString text = level.trimmed();
  if (text.isEmpty()) text = QString::fromLocal8Bit(qgetenv("PRISM_LOG_LEVEL")).trimmed();
  if (text.isEmpty()) text = QStringLiteral("info");
  const LogLevel parsed = parse_log_level(text).value_or(LogLevel::Info);
  g_level.store(static_cast<int>(parsed));
  if (!g_installed.exchange(true)) {
    qInstallMessageHandler(message_handler);
  }
  return parsed;
}

void uninstall_logging() {
  if (g_installed.exchange(false)) {
    qInstallMessageHandler(nullptr);
  }
}

void set_log_sink_for_test(LogSink sink) {
  std::lock_guard<std::mutex> lock(g_sink_mutex);
  g_sink = std::move(sink);
}

void set_log_level_for_test(LogLevel level) {
  g_level.store(static_cast<int>(level));
}

}  // namespace prism::app

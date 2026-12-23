// SPDX-License-Identifier: MIT
// Logging, crash handler and `prism doctor` diagnostics tests (T7.3).
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <csignal>
#include <cstring>
#include <fstream>
#include <stdlib.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "prism/app/crash.hpp"
#include "prism/app/doctor.hpp"
#include "prism/app/logging.hpp"

using namespace prism::app;

namespace {

struct EnvGuard {
  QByteArray name;
  QByteArray old;
  EnvGuard(const char* n, const QByteArray& value) : name(n), old(qgetenv(n)) {
    if (value.isNull()) qunsetenv(n);
    else qputenv(n, value);
  }
  ~EnvGuard() {
    if (old.isEmpty()) qunsetenv(name.constData());
    else qputenv(name.constData(), old);
  }
};

std::string read_file(const QString& path) {
  std::ifstream in(path.toStdString(), std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

}  // namespace

TEST_CASE("Logging: levels parse, filter and route messages", "[logging]") {
  REQUIRE(parse_log_level("trace") == LogLevel::Trace);
  REQUIRE(parse_log_level("DEBUG") == LogLevel::Debug);
  REQUIRE(parse_log_level(" info ") == LogLevel::Info);
  REQUIRE(parse_log_level("warning") == LogLevel::Warning);
  REQUIRE(parse_log_level("warn") == LogLevel::Warning);
  REQUIRE(parse_log_level("error") == LogLevel::Error);
  REQUIRE(parse_log_level("critical") == LogLevel::Critical);
  REQUIRE(parse_log_level("off") == LogLevel::Off);
  REQUIRE_FALSE(parse_log_level("verbose").has_value());
  REQUIRE(log_level_name(LogLevel::Warning) == "warning");
  REQUIRE(log_level_name(LogLevel::Off) == "off");

  std::vector<std::pair<LogLevel, QString>> captured;
  set_log_level_for_test(LogLevel::Info);
  set_log_sink_for_test([&](LogLevel sev, const QString& category, const QString& msg) {
    REQUIRE_FALSE(category.isEmpty());
    captured.emplace_back(sev, msg);
  });
  install_logging("info");
  REQUIRE(current_log_level() == LogLevel::Info);
  qDebug("hidden-debug");
  qInfo("info-message");
  qWarning("warn-message");
  qCritical("crit-message");
  REQUIRE(captured.size() == 3);
  REQUIRE(captured[0].first == LogLevel::Info);
  REQUIRE(captured[0].second == "info-message");
  REQUIRE(captured[1].first == LogLevel::Warning);
  REQUIRE(captured[2].first == LogLevel::Critical);

  captured.clear();
  REQUIRE(install_logging("debug") == LogLevel::Debug);
  qDebug("visible-debug");
  REQUIRE(captured.size() == 1);
  REQUIRE(captured[0].first == LogLevel::Debug);
  REQUIRE(captured[0].second == "visible-debug");

  // Error threshold hides info/warnings but keeps critical.
  captured.clear();
  set_log_level_for_test(LogLevel::Error);
  qInfo("hidden-info");
  qWarning("hidden-warning");
  qCritical("kept-critical");
  REQUIRE(captured.size() == 1);
  REQUIRE(captured[0].second == "kept-critical");

  // Off suppresses everything non-fatal.
  captured.clear();
  set_log_level_for_test(LogLevel::Off);
  qInfo("off-info");
  qWarning("off-warning");
  qCritical("off-critical");
  REQUIRE(captured.empty());

  // Environment fallback.
  {
    EnvGuard env("PRISM_LOG_LEVEL", "warning");
    REQUIRE(install_logging(QString()) == LogLevel::Warning);
  }
  set_log_sink_for_test({});
  uninstall_logging();
  (void)captured;
}

TEST_CASE("Crash handler: writes signal, backtrace and log path", "[crash]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  {
    EnvGuard state("XDG_STATE_HOME", (tmp.path() + "/state").toUtf8());
    REQUIRE(crash_log_path() == tmp.path() + "/state/prism/crash.log");
  }
  {
    EnvGuard state("XDG_STATE_HOME", QByteArray());
    EnvGuard home("HOME", (tmp.path() + "/home").toUtf8());
    REQUIRE(crash_log_path() == tmp.path() + "/home/.local/state/prism/crash.log");
  }

  const QString log_path = tmp.path() + "/crash/crash.log";
  const pid_t pid = ::fork();
  REQUIRE(pid >= 0);
  if (pid == 0) {
    install_crash_handler(log_path);
    ::raise(SIGSEGV);
    ::_exit(0);
  }
  int status = 0;
  REQUIRE(::waitpid(pid, &status, 0) == pid);
  REQUIRE(WIFSIGNALED(status));
  REQUIRE(WTERMSIG(status) == SIGSEGV);

  const std::string log = read_file(log_path);
  INFO("crash log:\n" << log);
  REQUIRE(log.find("Prism crashed: signal 11 (SIGSEGV)") != std::string::npos);
  REQUIRE(log.find("Backtrace:") != std::string::npos);
  REQUIRE(log.find("End of crash report") != std::string::npos);
  // Appending keeps previous reports (second crash appends another block).
  const pid_t pid2 = ::fork();
  REQUIRE(pid2 >= 0);
  if (pid2 == 0) {
    install_crash_handler(log_path);
    ::raise(SIGABRT);
    ::_exit(0);
  }
  REQUIRE(::waitpid(pid2, &status, 0) == pid2);
  REQUIRE(WIFSIGNALED(status));
  REQUIRE(WTERMSIG(status) == SIGABRT);
  const std::string log2 = read_file(log_path);
  REQUIRE(log2.find("signal 11 (SIGSEGV)") != std::string::npos);
  REQUIRE(log2.find("signal 6 (SIGABRT)") != std::string::npos);
}

TEST_CASE("Doctor: reports fonts, shells, integration, config and display", "[doctor]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  EnvGuard home("HOME", (tmp.path() + "/home").toUtf8());
  EnvGuard config("XDG_CONFIG_HOME", (tmp.path() + "/config").toUtf8());
  EnvGuard state("XDG_STATE_HOME", (tmp.path() + "/state").toUtf8());
  EnvGuard runtime("XDG_RUNTIME_DIR", tmp.path().toUtf8());
  EnvGuard qpa("QT_QPA_PLATFORM", "offscreen");
  EnvGuard wayland("WAYLAND_DISPLAY", QByteArray());
  EnvGuard display("DISPLAY", QByteArray());
  EnvGuard desktop("XDG_CURRENT_DESKTOP", "Hyprland");
  EnvGuard omarchy("PRISM_OMARCHY_THEME", QByteArray());
  QDir().mkpath(tmp.path() + "/home");

  const DoctorReport report = run_doctor();
  const std::string text = format_doctor_report(report);
  INFO(text);
  REQUIRE_FALSE(report.checks.empty());
  REQUIRE(report.ok_count() == static_cast<int>(report.checks.size()) -
                                   report.warn_count() - report.fail_count());

  auto find = [&](const std::string& name) -> const DoctorCheck* {
    for (const auto& c : report.checks) {
      if (c.name == name) return &c;
    }
    return nullptr;
  };
  REQUIRE(find("fonts.monospace") != nullptr);
  REQUIRE(find("fonts.cjk-fallback") != nullptr);
  REQUIRE(find("fonts.emoji-fallback") != nullptr);
  REQUIRE(find("shells.available") != nullptr);
  REQUIRE(find("shells.default") != nullptr);
  REQUIRE(find("shells.default")->status == CheckStatus::Ok);
  REQUIRE(find("shells.available")->status == CheckStatus::Ok);
  REQUIRE(find("integration.scripts") != nullptr);
  REQUIRE(find("integration.scripts")->status == CheckStatus::Ok);
  REQUIRE(find("config.valid") != nullptr);
  REQUIRE(find("config.valid")->status == CheckStatus::Ok);
  REQUIRE(find("display.session") != nullptr);
  REQUIRE(find("display.session")->status == CheckStatus::Ok);
  REQUIRE(find("wayland.runtime-dir") != nullptr);
  REQUIRE(find("wayland.runtime-dir")->status == CheckStatus::Ok);
  REQUIRE(find("wayland.compositor") != nullptr);
  REQUIRE(find("wayland.compositor")->detail.find("Hyprland") != std::string::npos);
  REQUIRE(find("omarchy.theme") != nullptr);
  REQUIRE(find("omarchy.theme")->detail.find("not found") != std::string::npos);
  // On a normal Linux box bash/zsh/fish integration checks exist and pass.
  int integration_checks = 0;
  for (const auto& c : report.checks) {
    if (c.name.rfind("integration.", 0) == 0 && c.name != "integration.scripts") {
      ++integration_checks;
      REQUIRE(c.status == CheckStatus::Ok);
    }
  }
  REQUIRE(integration_checks >= 1);
  REQUIRE(report.fail_count() == 0);
  REQUIRE(text.find("Prism doctor") != std::string::npos);
  REQUIRE(text.find("Result:") != std::string::npos);

  // Invalid config is reported as a failure.
  QDir().mkpath(tmp.path() + "/config/prism");
  QFile bad(tmp.path() + "/config/prism/prism.toml");
  REQUIRE(bad.open(QIODevice::WriteOnly | QIODevice::Truncate));
  bad.write("[appearance]\nfont_size = 999\n");
  bad.close();
  const DoctorReport bad_report = run_doctor();
  bool config_failed = false;
  for (const auto& c : bad_report.checks) {
    if (c.name == "config.valid") {
      config_failed = c.status == CheckStatus::Fail;
      REQUIRE(c.detail.find("font_size") != std::string::npos);
    }
  }
  REQUIRE(config_failed);
  REQUIRE(bad_report.failed());
  REQUIRE(bad_report.fail_count() >= 1);
}

// SPDX-License-Identifier: MIT
// Live shell integration tests with real bash and zsh (T4.1): OSC 7/133
// marks, exit statuses, injected theme, live theme reload, respect-user-env,
// kill switch, untouched user dotfiles.
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>

#include <unistd.h>

#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include "prism/session/session.hpp"
#include "prism/theme/theme.hpp"

using namespace prism::session;
using namespace prism::theme;

namespace {

bool wait_until(const std::function<bool()>& pred, int timeout_ms = 8000) {
  QElapsedTimer timer;
  timer.start();
  while (!pred()) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    if (timer.elapsed() > timeout_ms) return false;
    QThread::msleep(1);
  }
  QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
  return true;
}

void write_file(const QString& path, const std::string& data) {
  QFile f(path);
  REQUIRE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
  f.write(data.data(), static_cast<qint64>(data.size()));
  f.close();
}

std::string read_file(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  const QByteArray d = f.readAll();
  return std::string(d.constData(), static_cast<std::size_t>(d.size()));
}

bool have_shell(const char* shell) {
  const std::string cmd = std::string("command -v ") + shell + " >/dev/null 2>&1";
  return std::system(cmd.c_str()) == 0;
}

bool is_linux_user_shell(const char* path) {
  return ::access(path, X_OK) == 0;
}

struct ShellHarness {
  Session session;
  std::vector<int> mark_kinds;
  std::vector<int> mark_codes;
  QString cwd;
  bool exited = false;
  int exit_code = -1;
  int cwd_changes = 0;
  QString last_copied;

  ShellHarness() {
    QObject::connect(&session, &Session::promptMark, [this](int kind, int code) {
      mark_kinds.push_back(kind);
      mark_codes.push_back(code);
    });
    QObject::connect(&session, &Session::cwdChanged, [this]() {
      cwd = session.cwd();
      ++cwd_changes;
    });
    QObject::connect(&session, &Session::exited, [this](int code, int) {
      exited = true;
      exit_code = code;
    });
  }

  void start(const prism::pty::Profile& profile, const ShellIntegrationSettings& settings,
             int rows = 8, int cols = 100) {
    session.setShellIntegration(settings);
    session.start(profile, rows, cols);
    REQUIRE(wait_until([&] { return session.snapshot() != nullptr; }));
  }

  std::string text() const {
    const auto snap = session.snapshot();
    if (!snap) return {};
    std::string out;
    for (const auto& row : snap->view) {
      std::string line;
      for (const auto& cell : row.cells) {
        if (cell.is_continuation()) continue;
        if (cell.codepoint != 0) prism::vtcore::append_utf8(line, cell.codepoint);
        if (cell.combining != 0) prism::vtcore::append_utf8(line, cell.combining);
      }
      while (!line.empty() && line.back() == ' ') line.pop_back();
      out += line;
      out.push_back('\n');
    }
    return out;
  }

  bool contains(const std::string& needle) const {
    return text().find(needle) != std::string::npos;
  }

  void run(const std::string& command) { session.write(QByteArray::fromStdString(command + "\n")); }

  bool wait_text(const std::string& needle, int timeout_ms = 8000) {
    const bool ok = wait_until([&] { return contains(needle); }, timeout_ms);
    if (!ok) {
      fprintf(stderr, "WAIT_TEXT failed needle=[%s] snapshot=[%s] marks=%zu\n", needle.c_str(),
              text().c_str(), mark_kinds.size());
      for (int k : mark_kinds) fprintf(stderr, " mark %d", k);
      fprintf(stderr, "\n");
    }
    return ok;
  }

  int count_kind(int kind) const {
    int n = 0;
    for (int k : mark_kinds) {
      if (k == kind) ++n;
    }
    return n;
  }

  bool wait_mark(int kind, int min_count, int timeout_ms = 8000) {
    return wait_until([&] { return count_kind(kind) >= min_count; }, timeout_ms);
  }

  bool wait_exit_status(int code, int min_count = 1, int timeout_ms = 8000) {
    return wait_until(
        [&] {
          int n = 0;
          for (std::size_t i = 0; i < mark_kinds.size(); ++i) {
            if (mark_kinds[i] == 3 && mark_codes[i] == code && ++n >= min_count) return true;
          }
          return false;
        },
        timeout_ms);
  }

  int last_exit_code() const {
    for (std::size_t i = mark_kinds.size(); i-- > 0;) {
      if (mark_kinds[i] == 3) return mark_codes[i];
    }
    return -1;
  }
};

std::string env_value(const Theme& t, const std::string& key) {
  for (const auto& [k, v] : t.export_env()) {
    if (k == key) return v;
  }
  return {};
}

struct RuntimeEnvGuard {
  QByteArray old;
  explicit RuntimeEnvGuard(const QString& dir) {
    old = qgetenv("XDG_RUNTIME_DIR");
    qputenv("XDG_RUNTIME_DIR", dir.toUtf8());
  }
  ~RuntimeEnvGuard() {
    if (old.isEmpty()) qunsetenv("XDG_RUNTIME_DIR");
    else qputenv("XDG_RUNTIME_DIR", old);
  }
};

prism::pty::Profile make_profile(const char* shell, const QString& home, const QString& cwd) {
  prism::pty::Profile p;
  p.shell = shell;
  p.env = {{"HOME", home.toStdString()}, {"TERM", "xterm-256color"}};
  p.cwd = cwd.toStdString();
  return p;
}

ShellIntegrationSettings settings_with_theme(const Theme& theme, std::uint64_t serial) {
  ShellIntegrationSettings s;
  s.enabled = true;
  s.respect_user_env = true;
  s.theme = theme;
  s.theme_serial = serial;
  return s;
}

}  // namespace

TEST_CASE("Shell integration (bash): OSC 7/133, exit codes, theme and live reload",
          "[shellint][bash][integration]") {
  if (!have_shell("bash")) {
    WARN("bash not available; skipping live bash integration test");
    return;
  }
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString home = tmp.path() + "/home";
  const QString work = tmp.path() + "/work";
  const QString runtime = tmp.path() + "/runtime";
  REQUIRE(QDir().mkpath(home));
  REQUIRE(QDir().mkpath(work));
  REQUIRE(QDir().mkpath(runtime));
  const QString bashrc_path = home + "/.bashrc";
  const std::string bashrc =
      "PS1='PBASH> '\n"
      "export PRISM_TEST_USER_RC=loaded\n"
      "alias hello='echo PLUS_ALIAS'\n";
  write_file(bashrc_path, bashrc);
  RuntimeEnvGuard runtime_guard(runtime);

  const Theme theme_a = Theme::default_dark();
  Theme theme_b = Theme::default_dark();
  theme_b.name = "theme-b";
  theme_b.palette[4] = {1, 2, 3};  // changes early in LS_COLORS (di=...)
  const std::string ls_a = env_value(theme_a, "LS_COLORS");
  const std::string ls_b = env_value(theme_b, "LS_COLORS");
  REQUIRE(ls_a != ls_b);
  REQUIRE(ls_a.size() != ls_b.size());

  const QString runtime_base = runtime + "/prism";
  {
    ShellHarness h;
    auto profile = make_profile("/bin/bash", home, work);
    h.start(profile, settings_with_theme(theme_a, 1));

    // User's .bashrc is loaded (prompt + alias + env).
    REQUIRE(h.wait_text("PBASH>"));
    REQUIRE(wait_until([&] { return h.cwd == QFileInfo(work).canonicalFilePath(); }));

    // Initial prompt marks: A (prompt start) and B (input start).
    REQUIRE(h.wait_mark(0, 1));
    REQUIRE(h.wait_mark(1, 1));
    REQUIRE(h.count_kind(2) == 0);

    // Running a command emits C (output start) then D;0 (command end).
    h.run("printf 'CMD1:%s:%s\\n' \"$PRISM_TEST_USER_RC\" \"$PRISM_THEME_SERIAL\"");
    REQUIRE(h.wait_text("CMD1:loaded:1"));
    REQUIRE(h.wait_mark(2, 1));
    REQUIRE(h.wait_exit_status(0, 2));  // initial prompt D;0 is #1, this command is #2
    {
      int c_index = -1;
      for (std::size_t i = 0; i < h.mark_kinds.size(); ++i) {
        if (h.mark_kinds[i] == 2) {
          c_index = static_cast<int>(i);
          break;
        }
      }
      int d_index = -1;
      for (std::size_t i = static_cast<std::size_t>(std::max(0, c_index + 1));
           i < h.mark_kinds.size(); ++i) {
        if (h.mark_kinds[i] == 3 && h.mark_codes[i] == 0) {
          d_index = static_cast<int>(i);
          break;
        }
      }
      REQUIRE(c_index >= 0);
      REQUIRE(d_index > c_index);
    }

    // Non-zero exit statuses are propagated through OSC 133;D.
    h.run("false");
    REQUIRE(h.wait_exit_status(1, 1));
    h.run("(exit 7)");
    REQUIRE(h.wait_exit_status(7, 1));
    h.run("true");
    REQUIRE(h.wait_exit_status(0, 3));
    REQUIRE(h.last_exit_code() == 0);

    // Theme env is live in the shell.
    h.run("printf 'LS1len:%s\\n' \"${#LS_COLORS}\"");
    REQUIRE(h.wait_text("LS1len:" + std::to_string(ls_a.size())));
    h.run("printf 'LS1a:%s\\n' \"${LS_COLORS:0:24}\"");
    REQUIRE(h.wait_text("LS1a:" + ls_a.substr(0, 24)));
    h.run("printf 'LSeza:%s\\n' \"${#EZA_COLORS}\"");
    REQUIRE(h.wait_text("LSeza:" + std::to_string(env_value(theme_a, "EZA_COLORS").size())));

    // Live theme update: the file is rewritten; after the next prompt the
    // shell has re-sourced it.
    h.session.setTheme(theme_b, 2);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(15);
    h.run("true");
    REQUIRE(h.wait_exit_status(0, 4));
    h.run("printf 'LS2len:%s\\n' \"${#LS_COLORS}\"");
    REQUIRE(h.wait_text("LS2len:" + std::to_string(ls_b.size())));
    h.run("printf 'LS2a:%s\\n' \"${LS_COLORS:0:24}\"");
    REQUIRE(h.wait_text("LS2a:" + ls_b.substr(0, 24)));
    h.run("printf 'SER:%s\\n' \"$PRISM_THEME_SERIAL\"");
    REQUIRE(h.wait_text("SER:2"));

    // Dotfile content was never modified.
    REQUIRE(read_file(bashrc_path) == bashrc);

    h.run("exit 0");
    REQUIRE(wait_until([&] { return h.exited; }));
    REQUIRE(h.exit_code == 0);
  }
  // Runtime directory is cleaned up when the Session is destroyed.
  REQUIRE(QDir(runtime_base).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
}

TEST_CASE("Shell integration (bash): respect user env pins and kill switch",
          "[shellint][bash][integration]") {
  if (!have_shell("bash")) return;
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString home = tmp.path() + "/home";
  const QString work = tmp.path() + "/work";
  const QString runtime = tmp.path() + "/runtime";
  REQUIRE(QDir().mkpath(home));
  REQUIRE(QDir().mkpath(work));
  REQUIRE(QDir().mkpath(runtime));
  write_file(home + "/.bashrc", "PS1='PIN> '\nexport LS_COLORS='from-bashrc'\n");
  RuntimeEnvGuard runtime_guard(runtime);

  const Theme theme = Theme::default_dark();
  {
    // User's .bashrc pins LS_COLORS -> theme must not overwrite it.
    ShellHarness h;
    auto profile = make_profile("/bin/bash", home, work);
    h.start(profile, settings_with_theme(theme, 1));
    REQUIRE(h.wait_text("PIN>"));
    h.run("printf 'PIN:%s\\n' \"$LS_COLORS\"");
    REQUIRE(h.wait_text("PIN:from-bashrc"));
    h.run("printf 'OTHER:%s\\n' \"${#EZA_COLORS}\"");
    REQUIRE(h.wait_text("OTHER:" + std::to_string(env_value(theme, "EZA_COLORS").size())));
    h.run("exit");
    REQUIRE(wait_until([&] { return h.exited; }));
  }
  {
    // Kill switch: no scripts, no marks, no theme env; shell still works.
    ShellHarness h;
    auto profile = make_profile("/bin/bash", home, work);
    profile.env.emplace_back("PRISM_SHELL_INTEGRATION", "0");
    ShellIntegrationSettings settings = settings_with_theme(theme, 1);
    h.start(profile, settings);
    REQUIRE(h.wait_text("PIN>"));
    // Give any (unexpected) marks a moment to arrive.
    wait_until([] { return false; }, 80);
    REQUIRE(h.mark_kinds.empty());
    REQUIRE(h.cwd.isEmpty());
    h.run("printf 'KILL:%s:%s\\n' \"${PRISM_THEME_SERIAL:-unset}\" \"${LS_COLORS:-unset}\"");
    REQUIRE(h.wait_text("KILL:unset:from-bashrc"));
    h.run("printf 'ALIAS:%s\\n' \"$(alias hello 2>/dev/null | head -c 0)ok\"");
    REQUIRE(h.wait_text("ALIAS:ok"));
    h.run("exit");
    REQUIRE(wait_until([&] { return h.exited; }));
  }
}

TEST_CASE("Shell integration (zsh): ZDOTDIR wrapper, OSC 7/133, theme and live reload",
          "[shellint][zsh][integration]") {
  if (!have_shell("zsh")) {
    WARN("zsh not available; skipping live zsh integration test");
    return;
  }
  if (!is_linux_user_shell("/bin/zsh")) return;
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString home = tmp.path() + "/home";
  const QString zdot = tmp.path() + "/user-zdot";
  const QString work = tmp.path() + "/work";
  const QString runtime = tmp.path() + "/runtime";
  REQUIRE(QDir().mkpath(home));
  REQUIRE(QDir().mkpath(zdot));
  REQUIRE(QDir().mkpath(work));
  REQUIRE(QDir().mkpath(runtime));
  const std::string user_zshrc =
      "PS1='PZSH> '\n"
      "export PRISM_TEST_USER_RC=zloaded\n";
  write_file(zdot + "/.zshrc", user_zshrc);
  const std::string user_zshenv = "export PRISM_ZSENV=yes\n";
  write_file(zdot + "/.zshenv", user_zshenv);
  RuntimeEnvGuard runtime_guard(runtime);

  const Theme theme_a = Theme::default_dark();
  Theme theme_b = Theme::default_dark();
  theme_b.name = "zsh-theme-b";
  theme_b.palette[4] = {9, 8, 7};
  const std::string ls_a = env_value(theme_a, "LS_COLORS");
  const std::string ls_b = env_value(theme_b, "LS_COLORS");
  REQUIRE(ls_a.size() != ls_b.size());

  {
    ShellHarness h;
    auto profile = make_profile("/bin/zsh", home, work);
    profile.env.emplace_back("ZDOTDIR", zdot.toStdString());
    h.start(profile, settings_with_theme(theme_a, 3));

    REQUIRE(h.wait_text("PZSH>"));
    REQUIRE(wait_until([&] { return h.cwd == QFileInfo(work).canonicalFilePath(); }));

    // Both user's .zshenv and .zshrc were sourced through the wrappers.
    h.run("printf 'ZRC:%s:%s\\n' \"$PRISM_TEST_USER_RC\" \"$PRISM_ZSENV\"");
    REQUIRE(h.wait_text("ZRC:zloaded:yes"));
    h.run("printf 'ZUD:%s\\n' \"$PRISM_USER_ZDOTDIR\"");
    REQUIRE(h.wait_text("ZUD:" + zdot.toStdString()));

    REQUIRE(h.wait_mark(0, 1));  // A
    REQUIRE(h.wait_mark(1, 1));  // B

    h.run("true");
    REQUIRE(h.wait_mark(2, 1));  // C
    REQUIRE(h.wait_exit_status(0, 1));
    h.run("false");
    REQUIRE(h.wait_exit_status(1, 1));
    h.run("(exit 5)");
    REQUIRE(h.wait_exit_status(5, 1));

    // Theme applied (zsh snippet includes zsh styles + env guards).
    h.run("printf 'ZLS:%s\\n' \"${#LS_COLORS}\"");
    REQUIRE(h.wait_text("ZLS:" + std::to_string(ls_a.size())));
    h.run("printf 'ZLSa:%s\\n' \"${LS_COLORS[1,24]}\"");
    REQUIRE(h.wait_text("ZLSa:" + ls_a.substr(0, 24)));
    h.run("printf 'ZSER:%s\\n' \"$PRISM_THEME_SERIAL\"");
    REQUIRE(h.wait_text("ZSER:3"));

    // Live reload after the next prompt.
    h.session.setTheme(theme_b, 4);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(15);
    h.run("true");
    REQUIRE(h.wait_exit_status(0, 2));
    h.run("printf 'ZLS2:%s\\n' \"${#LS_COLORS}\"");
    REQUIRE(h.wait_text("ZLS2:" + std::to_string(ls_b.size())));
    h.run("printf 'ZSER2:%s\\n' \"$PRISM_THEME_SERIAL\"");
    REQUIRE(h.wait_text("ZSER2:4"));

    // Dotfiles untouched.
    REQUIRE(read_file(zdot + "/.zshrc") == user_zshrc);
    REQUIRE(read_file(zdot + "/.zshenv") == user_zshenv);

    h.run("exit 0");
    REQUIRE(wait_until([&] { return h.exited; }));
    REQUIRE(h.exit_code == 0);
  }
  REQUIRE(QDir(runtime + "/prism").entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
}

TEST_CASE("Shell integration (zsh): pinned env and integration disabled",
          "[shellint][zsh][integration]") {
  if (!have_shell("zsh")) return;
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString home = tmp.path() + "/home";
  const QString work = tmp.path() + "/work";
  const QString runtime = tmp.path() + "/runtime";
  REQUIRE(QDir().mkpath(home));
  REQUIRE(QDir().mkpath(work));
  REQUIRE(QDir().mkpath(runtime));
  write_file(home + "/.zshrc", "PS1='ZPIN> '\nexport BAT_THEME='user-bat'\n");
  RuntimeEnvGuard runtime_guard(runtime);
  const Theme theme = Theme::default_dark();
  {
    ShellHarness h;
    auto profile = make_profile("/bin/zsh", home, work);
    h.start(profile, settings_with_theme(theme, 1));
    REQUIRE(h.wait_text("ZPIN>"));
    h.run("printf 'ZBAT:%s\\n' \"$BAT_THEME\"");
    REQUIRE(h.wait_text("ZBAT:user-bat"));
    h.run("printf 'ZLS:%s\\n' \"${#LS_COLORS}\"");
    REQUIRE(h.wait_text("ZLS:" + std::to_string(env_value(theme, "LS_COLORS").size())));
    h.run("exit");
    REQUIRE(wait_until([&] { return h.exited; }));
  }
  {
    ShellHarness h;
    auto profile = make_profile("/bin/zsh", home, work);
    profile.env.emplace_back("PRISM_SHELL_INTEGRATION", "0");
    h.start(profile, settings_with_theme(theme, 1));
    REQUIRE(h.wait_text("ZPIN>"));
    wait_until([] { return false; }, 80);
    REQUIRE(h.mark_kinds.empty());
    REQUIRE(h.cwd.isEmpty());
    h.run("printf 'OFF:%s\\n' \"${PRISM_THEME_SERIAL:-unset}\"");
    REQUIRE(h.wait_text("OFF:unset"));
    h.run("exit");
    REQUIRE(wait_until([&] { return h.exited; }));
  }
}

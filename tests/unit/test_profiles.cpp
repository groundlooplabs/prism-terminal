// SPDX-License-Identifier: MIT
// Profiles resolution tests (T4.2): shell detection, argv/env/cwd, login
// shell, theme/font overrides and end-to-end launch through Workspace.
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>

#include <unistd.h>

#include <cstdlib>
#include <string>

#include "prism/config/config.hpp"
#include "prism/pty/process.hpp"
#include "prism/session/profiles.hpp"
#include "prism/session/workspace.hpp"
#include "prism/theme/theme.hpp"

using namespace prism::session;

namespace {

bool wait_until(const std::function<bool()>& pred, int timeout_ms = 5000) {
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

std::string snapshot_text(Session* s) {
  if (s == nullptr || !s->snapshot()) return {};
  std::string out;
  for (const auto& row : s->snapshot()->view) {
    std::string line;
    for (const auto& cell : row.cells) {
      if (cell.is_continuation()) continue;
      if (cell.codepoint != 0) prism::vtcore::append_utf8(line, cell.codepoint);
      if (cell.combining != 0) prism::vtcore::append_utf8(line, cell.combining);
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    out += line;
    out += '\n';
  }
  return out;
}

}  // namespace

TEST_CASE("Shell detection: /etc/shells list and default_shell", "[profiles][pty]") {
  const auto shells = prism::pty::available_shells();
  REQUIRE_FALSE(shells.empty());
  for (const auto& s : shells) {
    REQUIRE(s.front() == '/');
    REQUIRE(::access(s.c_str(), X_OK) == 0);
  }
  bool has_sh = false;
  for (const auto& s : shells) {
    if (s.find("/sh") != std::string::npos) has_sh = true;
  }
  REQUIRE(has_sh);

  const QByteArray old_shell = qgetenv("SHELL");
  qputenv("SHELL", QByteArray("/bin/bash"));
  REQUIRE(::access("/bin/bash", X_OK) == 0);
  REQUIRE(prism::pty::default_shell() == "/bin/bash");

  // Nonexistent $SHELL falls back to passwd / /etc/shells (not the bad path).
  qputenv("SHELL", QByteArray("/nonexistent/shell"));
  const std::string detected = prism::pty::default_shell();
  REQUIRE(detected != "/nonexistent/shell");
  REQUIRE(detected.front() == '/');
  REQUIRE(::access(detected.c_str(), X_OK) == 0);

  if (old_shell.isEmpty()) qunsetenv("SHELL");
  else qputenv("SHELL", old_shell);
}

TEST_CASE("Profiles: resolve defaults and explicit fields", "[profiles]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());

  auto config = prism::config::Config::defaults();
  auto def = resolve_profile(config);
  REQUIRE(def.has_value());
  REQUIRE(def->name == "default");
  REQUIRE(def->pty.shell == prism::pty::default_shell());
  REQUIRE(def->pty.term == "xterm-256color");
  REQUIRE_FALSE(def->pty.login_shell);
  REQUIRE(def->pty.args.empty());
  REQUIRE(def->pty.env.empty());
  REQUIRE(def->pty.cwd.empty());
  REQUIRE(def->theme == "prism-dark");
  REQUIRE(def->font_family == "monospace");
  REQUIRE(def->font_size == Approx(14.0));
  REQUIRE(def->line_height == Approx(1.15));
  REQUIRE(def->ligatures);

  prism::config::ProfileConfig work;
  work.name = "work";
  work.shell = "/bin/bash";
  work.args = {"--noprofile", "--norc"};
  work.env = {{"EDITOR", "nvim"}, {"PRISM_PROFILE_TEST", "1"}};
  work.cwd = tmp.path().toStdString();
  work.login_shell = true;
  work.theme = "nord";
  work.font_family = "Fira Code";
  work.font_size = 13.0;
  config.profiles.push_back(work);
  REQUIRE(config.set_flat("shell.default_profile", "work"));
  REQUIRE(config.set_flat("appearance.font_size", "16.0"));
  REQUIRE(config.set_flat("appearance.line_height", "1.2"));
  REQUIRE(config.set_flat("appearance.ligatures", "false"));

  const auto resolved = resolve_profile(config);  // default -> work
  REQUIRE(resolved.has_value());
  REQUIRE(resolved->name == "work");
  REQUIRE(resolved->pty.shell == "/bin/bash");
  REQUIRE(resolved->pty.args == std::vector<std::string>{"--noprofile", "--norc"});
  REQUIRE(resolved->pty.env ==
          (std::vector<std::pair<std::string, std::string>>{{"EDITOR", "nvim"},
                                                             {"PRISM_PROFILE_TEST", "1"}}));
  REQUIRE(resolved->pty.cwd == tmp.path().toStdString());
  REQUIRE(resolved->pty.login_shell);
  REQUIRE(resolved->theme == "nord");
  REQUIRE(resolved->font_family == "Fira Code");
  REQUIRE(resolved->font_size == Approx(13.0));
  REQUIRE(resolved->line_height == Approx(1.2));
 REQUIRE_FALSE(resolved->ligatures);

  REQUIRE(profile_names(config) == std::vector<std::string>{"default", "work"});
  const auto def_again = resolve_profile(config, "default");
  REQUIRE(def_again.has_value());
  REQUIRE(def_again->name == "default");
  REQUIRE(def_again->pty.shell != "");
  // The default profile has no per-profile overrides: globals apply.
  REQUIRE(def_again->theme == "prism-dark");
  REQUIRE(def_again->font_family == "monospace");
  REQUIRE(def_again->font_size == Approx(16.0));
  REQUIRE(def_again->line_height == Approx(1.2));
  REQUIRE_FALSE(def_again->ligatures);

  // Profile with font_size 0 and empty theme/font falls back to globals.
  prism::config::ProfileConfig bare;
  bare.name = "bare";
  bare.font_size = 0.0;
  config.profiles.push_back(bare);
  const auto bare_res = resolve_profile(config, "bare");
  REQUIRE(bare_res.has_value());
  REQUIRE(bare_res->font_size == Approx(16.0));
  REQUIRE(bare_res->theme == "prism-dark");

  // Errors.
  std::string err;
  REQUIRE_FALSE(resolve_profile(config, "missing", &err).has_value());
  REQUIRE(err.find("unknown profile") != std::string::npos);

  prism::config::ProfileConfig bad_shell;
  bad_shell.name = "bad-shell";
  bad_shell.shell = "/nonexistent/shell-binary";
  config.profiles.push_back(bad_shell);
  err.clear();
  REQUIRE_FALSE(resolve_profile(config, "bad-shell", &err).has_value());
  REQUIRE(err.find("shell") != std::string::npos);

  prism::config::ProfileConfig bad_cwd;
  bad_cwd.name = "bad-cwd";
  bad_cwd.cwd = tmp.path().toStdString() + "/does-not-exist";
  config.profiles.push_back(bad_cwd);
  err.clear();
  REQUIRE_FALSE(resolve_profile(config, "bad-cwd", &err).has_value());
  REQUIRE(err.find("cwd") != std::string::npos);

  // Bare shell names resolve through /etc/shells.
  if (::access("/bin/bash", X_OK) == 0) {
    prism::config::ProfileConfig named;
    named.name = "named";
    named.shell = "bash";
    config.profiles.push_back(named);
    const auto named_res = resolve_profile(config, "named");
    REQUIRE(named_res.has_value());
    REQUIRE(named_res->pty.shell == "/bin/bash");
  }
  prism::config::ProfileConfig bogus_name;
  bogus_name.name = "bogus-name";
  bogus_name.shell = "not-a-real-shell";
  config.profiles.push_back(bogus_name);
  err.clear();
  REQUIRE_FALSE(resolve_profile(config, "bogus-name", &err).has_value());
  REQUIRE(err.find("/etc/shells") != std::string::npos);
}

TEST_CASE("Profiles: TOML config profiles resolve and theme names are bundled", "[profiles]") {
  const std::string toml = R"(
[appearance]
theme = "tokyo-night"
font_family = "DejaVu Sans Mono"
font_size = 15.0

[shell]
default_profile = "dev"

[[profiles]]
name = "default"

[[profiles]]
name = "dev"
shell = "/bin/bash"
args = ["-i"]
env = { DEV_PROFILE = "yes" }
login_shell = false
theme = "dracula"
font_family = "Fira Code"
font_size = 12.5
)";
  const auto parsed = prism::config::parse_config(toml);
  REQUIRE(parsed.ok());
  const auto profile = resolve_profile(parsed.config);
  REQUIRE(profile.has_value());
  REQUIRE(profile->name == "dev");
  REQUIRE(profile->pty.shell == "/bin/bash");
  REQUIRE(profile->pty.args == std::vector<std::string>{"-i"});
  REQUIRE(profile->theme == "dracula");
  REQUIRE(profile->font_family == "Fira Code");
  REQUIRE(profile->font_size == Approx(12.5));

  const auto default_profile = resolve_profile(parsed.config, "default");
  REQUIRE(default_profile.has_value());
  REQUIRE(default_profile->theme == "tokyo-night");
  REQUIRE(default_profile->font_family == "DejaVu Sans Mono");
  REQUIRE(default_profile->font_size == Approx(15.0));

  // Theme names resolve to bundled themes.
  REQUIRE(prism::theme::Theme::bundled_by_name("dracula").has_value());
  REQUIRE(prism::theme::Theme::bundled_by_name("tokyo-night").has_value());
  REQUIRE(prism::theme::Theme::bundled_by_name("dracula")->light == false);
  REQUIRE(prism::theme::Theme::bundled_by_name("prism-light")->light == true);
  REQUIRE_FALSE(prism::theme::Theme::bundled_by_name("nope").has_value());
}

TEST_CASE("Profiles: resolved profile launches through Workspace end-to-end", "[profiles]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString work = tmp.path() + "/work";
  REQUIRE(QDir().mkpath(work));

  prism::config::Config config = prism::config::Config::defaults();
  prism::config::ProfileConfig p;
  p.name = "default";
  p.shell = "/bin/bash";
  p.args = {"-c", "printf 'PROF:%s|%s|%s\\n' \"$PWD\" \"$PB_VAR\" \"$PB_SHELL\"; read x"};
  p.env = {{"PB_VAR", "profile-value"}, {"PB_SHELL", "/bin/bash"}};
  p.cwd = work.toStdString();
  config.profiles = {p};

  const auto resolved = resolve_profile(config);
  REQUIRE(resolved.has_value());

  Workspace workspace;
  workspace.setDefaultProfile(resolved->pty);
  ShellIntegrationSettings integration;
  integration.enabled = false;  // bash -c needs no rc wrapper here
  workspace.setShellIntegration(integration);
  workspace.newTab();
  Session* session = workspace.activeSession();
  REQUIRE(session != nullptr);
  REQUIRE(wait_until([&] {
    return snapshot_text(session).find("PROF:") != std::string::npos;
  }));
  const std::string text = snapshot_text(session);
  const std::string canonical = QFileInfo(work).canonicalFilePath().toStdString();
  INFO("terminal text:\n" << text);
  REQUIRE(text.find(canonical) != std::string::npos);
  REQUIRE(text.find("profile-value") != std::string::npos);
  REQUIRE(text.find("|/bin/bash") != std::string::npos);
  session->write("\n");  // complete `read x`
  REQUIRE(wait_until([&] { return !session->isRunning(); }));
}

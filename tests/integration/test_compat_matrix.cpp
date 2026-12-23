// SPDX-License-Identifier: MIT
// Dotfile compatibility matrix (T4.4): bash/zsh/fish prompts, PROMPT_COMMAND
// arrays, omz/p10k/starship/fisher-style hook stacks and syntax-highlighting
// styles. Emulated dotfiles run everywhere; real plugin homes are exercised
// when PRISM_COMPAT_ZSH_HOMES / PRISM_COMPAT_FISH_HOME are provided by the
// container job.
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

namespace {

bool wait_until(const std::function<bool()>& pred, int timeout_ms = 12000) {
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
  QDir().mkpath(QFileInfo(path).absolutePath());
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

struct CompatHarness {
  Session session;
  std::vector<int> kinds;
  std::vector<int> codes;
  bool exited = false;
  int exit_code = -1;

  CompatHarness() {
    QObject::connect(&session, &Session::promptMark, [this](int kind, int code) {
      kinds.push_back(kind);
      codes.push_back(code);
    });
    QObject::connect(&session, &Session::exited, [this](int code, int) {
      exited = true;
      exit_code = code;
    });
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

  bool contains(const std::string& s) const { return text().find(s) != std::string::npos; }

  void send(const std::string& cmd) { session.write(QByteArray::fromStdString(cmd + "\n")); }

  bool wait_text(const std::string& s, int timeout_ms = 12000) {
    const bool ok = wait_until([&] { return contains(s); }, timeout_ms);
    if (!ok) {
      fprintf(stderr, "COMPAT wait_text failed [%s]; snapshot:\n%s\n", s.c_str(), text().c_str());
    }
    return ok;
  }

  int count(int kind) const {
    int n = 0;
    for (int k : kinds) {
      if (k == kind) ++n;
    }
    return n;
  }

  bool wait_kind(int kind, int n = 1, int timeout_ms = 12000) {
    return wait_until([&] { return count(kind) >= n; }, timeout_ms);
  }

  bool wait_code(int code, int min_count = 1, int timeout_ms = 12000) {
    return wait_until(
        [&] {
          int n = 0;
          for (std::size_t i = 0; i < kinds.size(); ++i) {
            if (kinds[i] == 3 && codes[i] == code && ++n >= min_count) return true;
          }
          return false;
        },
        timeout_ms);
  }

  bool has_error_text() const {
    const std::string t = text();
    for (const char* bad : {"command not found", "parse error", "syntax error", "unexpected token",
                            "no such file or directory", "bad pattern", "not found in PATH"}) {
      if (t.find(bad) != std::string::npos) {
        fprintf(stderr, "COMPAT error text [%s] in:\n%s\n", bad, t.c_str());
        return true;
      }
    }
    return false;
  }
};

struct RuntimeGuard {
  QByteArray old;
  explicit RuntimeGuard(const QString& dir) {
    old = qgetenv("XDG_RUNTIME_DIR");
    qputenv("XDG_RUNTIME_DIR", dir.toUtf8());
  }
  ~RuntimeGuard() {
    if (old.isEmpty()) qunsetenv("XDG_RUNTIME_DIR");
    else qputenv("XDG_RUNTIME_DIR", old);
  }
};

}  // namespace

TEST_CASE("Dotfile compat (bash): PROMPT_COMMAND array, custom PS0, aliases", "[compat][bash]") {
  if (!have_shell("bash")) return;
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString home = tmp.path() + "/home";
  const QString work = tmp.path() + "/work";
  const QString runtime = tmp.path() + "/runtime";
  REQUIRE(QDir().mkpath(home));
  REQUIRE(QDir().mkpath(work));
  REQUIRE(QDir().mkpath(runtime));

  const std::string bashrc =
      "PS0='[USERPS0]'\n"
      "PS1='BASHCOMPAT> '\n"
      "_user_precmd() { :; }\n"
      "PROMPT_COMMAND=(_user_precmd)\n"
      "source \"$HOME/.bash_aliases\"\n";
  const std::string aliases =
      "alias compat_alias='echo ALIASED'\n"
      "export COMPAT_RC=loaded\n";
  write_file(home + "/.bashrc", bashrc);
  write_file(home + "/.bash_aliases", aliases);

  RuntimeGuard guard(runtime);
  CompatHarness h;
  prism::pty::Profile p;
  p.shell = "/bin/bash";
  p.env = {{"HOME", home.toStdString()}, {"TERM", "xterm-256color"}};
  p.cwd = work.toStdString();
  ShellIntegrationSettings s;
  s.theme = prism::theme::Theme::default_dark();
  s.theme_serial = 1;
  h.session.setShellIntegration(s);
  h.session.start(p, 10, 100);
  REQUIRE(wait_until([&] { return h.session.snapshot() != nullptr; }));

  h.send("printf 'COMPAT_OK:%s:%s\\n' \"$COMPAT_RC\" \"$LS_COLORS\" | cut -c1-40");
  REQUIRE(h.wait_text("COMPAT_OK:loaded:"));
  REQUIRE(wait_until([&] { return h.contains("BASHCOMPAT>"); }));
  // User PS0 content is preserved by the integration.
  REQUIRE(h.wait_text("[USERPS0]"));
  REQUIRE(h.wait_kind(0));
  REQUIRE(h.wait_kind(2));
  REQUIRE(h.wait_code(0, 1));
  h.send("false");
  REQUIRE(h.wait_code(1, 1));
  h.send("compat_alias");
  REQUIRE(h.wait_text("ALIASED"));
  REQUIRE_FALSE(h.has_error_text());
  h.send("printf 'HLEN:%s\\n' \"${#LS_COLORS}\"");
  const std::size_t expected_len = prism::theme::Theme::default_dark()
                                       .export_env()
                                       .front()
                                       .second.size();
  // export_env()[0] is LS_COLORS.
  REQUIRE(h.wait_text("HLEN:" + std::to_string(expected_len)));
  REQUIRE(read_file(home + "/.bashrc") == bashrc);
  REQUIRE(read_file(home + "/.bash_aliases") == aliases);
  h.send("exit 0");
  REQUIRE(wait_until([&] { return h.exited; }));
  REQUIRE(h.exit_code == 0);
}

TEST_CASE("Dotfile compat (zsh): omz/p10k/starship-style prompts, hooks and highlight styles",
          "[compat][zsh]") {
  if (!have_shell("zsh")) return;
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString runtime = tmp.path() + "/runtime";
  REQUIRE(QDir().mkpath(runtime));

  struct Case {
    const char* name;
    std::string zshrc;
    std::string prompt;
    std::vector<std::pair<std::string, std::string>> extra_checks;
  };
  const std::vector<Case> cases = {
      {"omz",
       "setopt prompt_subst\n"
       "autoload -Uz add-zsh-hook\n"
       "_user_precmd() { COMPAT_PRE=1; return 0; }\n"
       "_user_preexec() { :; }\n"
       "add-zsh-hook precmd _user_precmd\n"
       "add-zsh-hook preexec _user_preexec\n"
       "typeset -A ZSH_HIGHLIGHT_STYLES\n"
       "ZSH_HIGHLIGHT_STYLES[path]='fg=blue'\n"
       "PROMPT='OMZ> '\n"
       "export COMPAT_RC=omz\n",
       "OMZ>",
       {{"printf 'OMZ:%s:%s\\n' \"$COMPAT_RC\" \"$COMPAT_PRE\"", "OMZ:omz:1"},
        {"printf 'HL:%s\\n' \"${ZSH_HIGHLIGHT_STYLES[command]}\"", "HL:fg=#7aa2f0,bold"}}},
      {"p10k",
       "setopt prompt_subst\n"
       "_p10k_precmd() { PROMPT='P10K> '; COMPAT_P10K=1; }\n"
       "precmd_functions+=(_p10k_precmd)\n"
       "export COMPAT_RC=p10k\n",
       "P10K>",
       {{"printf 'P10K:%s:%s\\n' \"$COMPAT_RC\" \"$COMPAT_P10K\"", "P10K:p10k:1"}}},
      {"starship",
       "setopt prompt_subst\n"
       "_compat_starship_prompt() { print -n 'STAR> '; }\n"
       "PROMPT='$(_compat_starship_prompt)'\n"
       "export COMPAT_RC=starship\n",
       "STAR>",
       {{"printf 'STAR:%s\\n' \"$COMPAT_RC\"", "STAR:starship"}}},
  };

  for (const auto& c : cases) {
    INFO("compat case " << c.name);
    const QString home = tmp.path() + "/" + c.name;
    const QString work = tmp.path() + "/work-" + c.name;
    REQUIRE(QDir().mkpath(home));
    REQUIRE(QDir().mkpath(work));
    write_file(home + "/.zshrc", c.zshrc);
    write_file(home + "/.zshenv", "export COMPAT_ZSENV=1\n");

    RuntimeGuard guard(runtime);
    CompatHarness h;
    prism::pty::Profile p;
    p.shell = "/bin/zsh";
    p.env = {{"HOME", home.toStdString()},
             {"TERM", "xterm-256color"},
             {"HISTFILE", "/dev/null"},
             {"ZDOTDIR", ""}};
    p.cwd = work.toStdString();
    ShellIntegrationSettings s;
    s.theme = prism::theme::Theme::default_dark();
    s.theme_serial = 1;
    h.session.setShellIntegration(s);
    h.session.start(p, 12, 100);
    REQUIRE(wait_until([&] { return h.session.snapshot() != nullptr; }));

    h.send("printf 'COMPAT_OK\\n'");
    REQUIRE(h.wait_text("COMPAT_OK", 15000));
    REQUIRE(wait_until([&] { return h.contains(c.prompt); }, 5000));
    REQUIRE_FALSE(h.has_error_text());
    REQUIRE(h.wait_kind(0, 1));
    REQUIRE(h.wait_kind(2, 1));
    REQUIRE(h.wait_code(0, 1));
    h.send("false");
    REQUIRE(h.wait_code(1, 1));
    h.send("(exit 6)");
    REQUIRE(h.wait_code(6, 1));
    for (const auto& [cmd, expected] : c.extra_checks) {
      h.send(cmd);
      REQUIRE(h.wait_text(expected));
    }
    // Live theme remains applied.
    const std::size_t ls_len = prism::theme::Theme::default_dark()
                                   .export_env()
                                   .front()
                                   .second.size();
    h.send("printf 'ZLEN:%s\\n' \"${#LS_COLORS}\"");
    REQUIRE(h.wait_text("ZLEN:" + std::to_string(ls_len)));
    REQUIRE_FALSE(h.has_error_text());

    // Dotfiles untouched.
    REQUIRE(read_file(home + "/.zshrc") == c.zshrc);
    REQUIRE(read_file(home + "/.zshenv") == "export COMPAT_ZSENV=1\n");
    h.send("exit 0");
    REQUIRE(wait_until([&] { return h.exited; }));
    REQUIRE(h.exit_code == 0);
  }
}

TEST_CASE("Dotfile compat (fish): prompt function and config load", "[compat][fish]") {
  const QString fish_home_env = qEnvironmentVariable("PRISM_COMPAT_FISH_HOME");
  if (!have_shell("fish")) {
    WARN("fish not installed; skipping live fish compatibility test");
    return;
  }
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString runtime = tmp.path() + "/runtime";
  REQUIRE(QDir().mkpath(runtime));
  QString home;
  QString work;
  std::string expected_prompt = "FISH>";
  if (!fish_home_env.isEmpty()) {
    // Container mode: real fish + fisher + starship config prepared externally.
    home = fish_home_env;
    work = tmp.path() + "/work";
    REQUIRE(QDir().mkpath(work));
    expected_prompt = "";
  } else {
    home = tmp.path() + "/home";
    work = tmp.path() + "/work";
    REQUIRE(QDir().mkpath(home + "/.config/fish"));
    REQUIRE(QDir().mkpath(work));
    const std::string config =
        "function fish_prompt\n"
        "    printf 'FISH> '\n"
        "end\n"
        "function fish_right_prompt\n"
        "    printf ''\n"
        "end\n"
        "set -gx COMPAT_RC fish\n";
    write_file(home + "/.config/fish/config.fish", config);
  }

  RuntimeGuard guard(runtime);
  CompatHarness h;
  prism::pty::Profile p;
  p.shell = "/usr/bin/fish";
  p.env = {{"HOME", home.toStdString()},
           {"XDG_CONFIG_HOME", (home + "/.config").toStdString()},
           {"TERM", "xterm-256color"}};
  p.cwd = work.toStdString();
  ShellIntegrationSettings s;
  s.theme = prism::theme::Theme::default_dark();
  s.theme_serial = 1;
  h.session.setShellIntegration(s);
  h.session.start(p, 12, 100);
  REQUIRE(wait_until([&] { return h.session.snapshot() != nullptr; }));

  h.send("printf 'COMPAT_OK\\n'");
  REQUIRE(h.wait_text("COMPAT_OK", 15000));
  if (!expected_prompt.empty()) {
    REQUIRE(wait_until([&] { return h.contains(expected_prompt); }, 5000));
  }
  REQUIRE_FALSE(h.has_error_text());
  REQUIRE(h.wait_kind(0, 1));
  REQUIRE(h.wait_kind(2, 1));
  REQUIRE(h.wait_code(0, 1));
  h.send("false");
  REQUIRE(h.wait_code(1, 1));
  h.send("sh -c 'exit 6'");
  REQUIRE(h.wait_code(6, 1));
  const std::size_t ls_len =
      prism::theme::Theme::default_dark().export_env().front().second.size();
  h.send("printf 'FLEN:%s\\n' (string length -- \"$LS_COLORS\")");
  REQUIRE(h.wait_text("FLEN:" + std::to_string(ls_len)));
  h.send("exit 0");
  REQUIRE(wait_until([&] { return h.exited; }));
  REQUIRE(h.exit_code == 0);
}

TEST_CASE("Dotfile compat: real plugin homes from container environment", "[compat][container]") {
  const QString homes = qEnvironmentVariable("PRISM_COMPAT_ZSH_HOMES");
  if (homes.isEmpty()) {
    WARN("PRISM_COMPAT_ZSH_HOMES not set; skipping real-plugin container homes");
    return;
  }
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString runtime = tmp.path() + "/runtime";
  REQUIRE(QDir().mkpath(runtime));
  int tested = 0;
  for (const QString& home : homes.split(':', Qt::SkipEmptyParts)) {
    if (!QDir(home).exists() || !QFile::exists(home + "/.zshrc")) continue;
    ++tested;
    INFO("container zsh home " << home.toStdString());
    const std::string zshrc = read_file(home + "/.zshrc");
    const QString work = tmp.path() + "/work";
    REQUIRE(QDir().mkpath(work));
    RuntimeGuard guard(runtime);
    CompatHarness h;
    prism::pty::Profile p;
    p.shell = "/bin/zsh";
    p.env = {{"HOME", home.toStdString()},
             {"TERM", "xterm-256color"},
             {"HISTFILE", "/dev/null"},
             {"ZDOTDIR", ""}};
    p.cwd = work.toStdString();
    ShellIntegrationSettings s;
    s.theme = prism::theme::Theme::default_dark();
    s.theme_serial = 1;
    h.session.setShellIntegration(s);
    h.session.start(p, 14, 120);
    REQUIRE(wait_until([&] { return h.session.snapshot() != nullptr; }));

    // Give slow plugin prompts (p10k gitstatus, starship) time to initialize.
    QThread::msleep(300);
    h.send("printf 'COMPAT_OK\\n'");
    REQUIRE(h.wait_text("COMPAT_OK", 25000));
    REQUIRE_FALSE(h.has_error_text());
    REQUIRE(h.wait_kind(0, 1));
    REQUIRE(h.wait_kind(2, 1));
    REQUIRE(h.wait_code(0, 1));
    h.send("false");
    REQUIRE(h.wait_code(1, 1));
    // Dotfiles untouched.
    REQUIRE(read_file(home + "/.zshrc") == zshrc);
    h.send("exit 0");
    REQUIRE(wait_until([&] { return h.exited; }, 15000));
  }
  REQUIRE(tested > 0);
}

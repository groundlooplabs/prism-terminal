// SPDX-License-Identifier: MIT
// Config system tests (T5.1): defaults/schema, TOML parsing/validation,
// unknown-key warnings, atomic persistence and live file-watch reload.
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>

#include <cstdio>
#include <fstream>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "prism/config/config.hpp"

using namespace prism::config;

namespace {

bool wait_until(const std::function<bool()>& pred, int timeout_ms = 3000) {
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

std::string read_text(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  const QByteArray d = f.readAll();
  return std::string(d.constData(), static_cast<std::size_t>(d.size()));
}

void write_text(const QString& path, const std::string& text) {
  QFile f(path);
  REQUIRE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
  f.write(text.data(), static_cast<qint64>(text.size()));
  f.close();
}

bool has_error_containing(const ConfigParseResult& r, const std::string& needle) {
  for (const auto& e : r.errors) {
    if (e.find(needle) != std::string::npos) return true;
  }
  return false;
}

bool has_warning_containing(const ConfigParseResult& r, const std::string& needle) {
  for (const auto& w : r.warnings) {
    if (w.find(needle) != std::string::npos) return true;
  }
  return false;
}

}  // namespace

TEST_CASE("Config: defaults and schema-driven flat access", "[config]") {
  Config d = Config::defaults();
  REQUIRE(d.appearance.theme == "prism-dark");
  REQUIRE(d.appearance.font_family == "monospace");
  REQUIRE(d.appearance.font_size == Approx(14.0));
  REQUIRE(d.appearance.line_height == Approx(1.15));
  REQUIRE(d.appearance.ligatures);
  REQUIRE(d.appearance.padding == Approx(10.0));
  REQUIRE(d.appearance.opacity == Approx(1.0));
  REQUIRE(d.appearance.background_opacity == Approx(1.0));
  REQUIRE(d.appearance.ui_scale == Approx(1.0));
  REQUIRE_FALSE(d.appearance.blur);
  REQUIRE_FALSE(d.appearance.reduce_motion);
  REQUIRE(d.terminal.scrollback_lines == 10000);
  REQUIRE(d.terminal.cursor_shape == "block");
  REQUIRE(d.terminal.cursor_blink);
  REQUIRE_FALSE(d.terminal.copy_on_select);
  REQUIRE(d.terminal.confirm_multiline_paste);
  REQUIRE(d.terminal.bell);
  REQUIRE(d.shell.integration);
  REQUIRE(d.shell.respect_user_env);
  REQUIRE(d.shell.default_profile == "default");
  REQUIRE_FALSE(d.omarchy.enabled);
  REQUIRE(d.profiles.size() == 1);
  REQUIRE(d.profiles[0].name == "default");
  REQUIRE(d.keybindings.empty());

  const auto& schema = config_schema();
  REQUIRE(schema.size() >= 18);
  std::set<std::string> keys;
  for (const auto& entry : schema) {
    REQUIRE(keys.insert(entry.key).second);
    REQUIRE_FALSE(entry.category.empty());
    REQUIRE_FALSE(entry.description.empty());
    REQUIRE(d.get_flat(entry.key) == std::optional<std::string>(entry.default_value));
    std::string err;
    // Default value is accepted (and idempotent).
    REQUIRE(d.set_flat(entry.key, entry.default_value, &err));
    REQUIRE(err.empty());
  }
  REQUIRE(keys.count("appearance.font_size"));
  REQUIRE(keys.count("terminal.scrollback_lines"));
  REQUIRE(keys.count("shell.default_profile"));
  REQUIRE(keys.count("omarchy.enabled"));

  // Valid updates.
  Config c = d;
  REQUIRE(c.set_flat("appearance.font_size", "16.5"));
  REQUIRE(c.appearance.font_size == Approx(16.5));
  REQUIRE(c.get_flat("appearance.font_size") == std::optional<std::string>("16.5"));
  REQUIRE(c.set_flat("appearance.line_height", "1.25"));
  REQUIRE(c.set_flat("appearance.ligatures", "false"));
  REQUIRE_FALSE(c.appearance.ligatures);
  REQUIRE(c.set_flat("appearance.blur", "true"));
  REQUIRE(c.appearance.blur);
  REQUIRE(c.set_flat("terminal.scrollback_lines", "25000"));
  REQUIRE(c.terminal.scrollback_lines == 25000);
  REQUIRE(c.set_flat("terminal.cursor_shape", "bar"));
  REQUIRE(c.terminal.cursor_shape == "bar");
  REQUIRE(c.set_flat("shell.respect_user_env", "0"));
  REQUIRE_FALSE(c.shell.respect_user_env);
  REQUIRE(c.get_flat("shell.respect_user_env") == std::optional<std::string>("false"));
  REQUIRE(c.set_flat("appearance.theme", "tokyo-night"));
  REQUIRE(c.appearance.theme == "tokyo-night");

  // Validation errors.
  auto bad = [&](const char* key, const char* value) {
    Config x = d;
    std::string err;
    REQUIRE_FALSE(x.set_flat(key, value, &err));
    REQUIRE_FALSE(err.empty());
  };
  bad("appearance.font_size", "3");
  bad("appearance.font_size", "100");
  bad("appearance.font_size", "huge");
  bad("appearance.line_height", "0.5");
  bad("appearance.padding", "-1");
  bad("appearance.opacity", "0.0");
  bad("terminal.scrollback_lines", "-5");
  bad("terminal.scrollback_lines", "1000001");
  bad("terminal.scrollback_lines", "12.5");
  bad("terminal.cursor_shape", "beam");
  bad("appearance.ligatures", "maybe");
  bad("appearance.theme", "");
  bad("appearance.font_family", "");
  bad("shell.default_profile", "missing");
  bad("no.such.key", "x");
  REQUIRE_FALSE(d.get_flat("no.such.key").has_value());
}

TEST_CASE("Config: TOML round-trip of all fields, profiles and keybindings", "[config][toml]") {
  Config c = Config::defaults();
  REQUIRE(c.set_flat("appearance.theme", "gruvbox-dark"));
  REQUIRE(c.set_flat("appearance.font_family", "DejaVu Sans Mono"));
  REQUIRE(c.set_flat("appearance.font_size", "15.5"));
  REQUIRE(c.set_flat("appearance.line_height", "1.2"));
  REQUIRE(c.set_flat("appearance.ligatures", "false"));
  REQUIRE(c.set_flat("appearance.padding", "4.5"));
  REQUIRE(c.set_flat("appearance.opacity", "0.92"));
  REQUIRE(c.set_flat("appearance.blur", "true"));
  REQUIRE(c.set_flat("appearance.reduce_motion", "true"));
  REQUIRE(c.set_flat("terminal.scrollback_lines", "50000"));
  REQUIRE(c.set_flat("terminal.cursor_shape", "underline"));
  REQUIRE(c.set_flat("terminal.cursor_blink", "false"));
  REQUIRE(c.set_flat("terminal.copy_on_select", "true"));
  REQUIRE(c.set_flat("terminal.confirm_multiline_paste", "false"));
  REQUIRE(c.set_flat("terminal.bell", "false"));
  REQUIRE(c.set_flat("shell.integration", "false"));
  REQUIRE(c.set_flat("shell.respect_user_env", "false"));

  ProfileConfig dev;
  dev.name = "dev";
  dev.shell = "/bin/zsh";
  dev.args = {"-l", "-i"};
  dev.env = {{"EDITOR", "nvim"}, {"FOO", "bar baz"}};
  dev.cwd = "/tmp/work";
  dev.login_shell = true;
  dev.theme = "nord";
  dev.font_family = "Fira Code";
  dev.font_size = 13.0;
  c.profiles.push_back(dev);
  REQUIRE(c.set_flat("shell.default_profile", "dev"));
  c.keybindings["Ctrl+Shift+T"] = "pane.splitRight";
  c.keybindings["F6"] = "tab.new";
  c.keybindings["Ctrl+K Ctrl+W"] = "tab.next";

  const std::string toml = c.to_toml();
  REQUIRE(toml.find("font_size = 15.5") != std::string::npos);
  REQUIRE(toml.find("line_height = 1.2") != std::string::npos);
  REQUIRE(toml.find("font_size = 13.0") != std::string::npos);

  const ConfigParseResult r = parse_config(toml);
  INFO("toml:\n" << toml);
  for (const auto& e : r.errors) INFO("error: " << e);
  for (const auto& w : r.warnings) INFO("warning: " << w);
  REQUIRE(r.ok());
  REQUIRE(r.warnings.empty());

  for (const auto& entry : config_schema()) {
    REQUIRE(r.config.get_flat(entry.key) == c.get_flat(entry.key));
  }
  REQUIRE(r.config.profiles.size() == 2);
  REQUIRE(r.config.profiles[0].name == "default");
  const auto& p = r.config.profiles[1];
  REQUIRE(p.name == "dev");
  REQUIRE(p.shell == "/bin/zsh");
  REQUIRE(p.args == std::vector<std::string>{"-l", "-i"});
  REQUIRE(p.env == (std::vector<std::pair<std::string, std::string>>{{"EDITOR", "nvim"},
                                                                     {"FOO", "bar baz"}}));
  REQUIRE(p.cwd == "/tmp/work");
  REQUIRE(p.login_shell);
  REQUIRE(p.theme == "nord");
  REQUIRE(p.font_family == "Fira Code");
  REQUIRE(p.font_size == Approx(13.0));
  REQUIRE(r.config.keybindings == c.keybindings);

  // Serializing the parsed config is stable.
  REQUIRE(r.config.to_toml() == toml);

  // Minimal / empty TOML yields defaults, no errors.
  const ConfigParseResult empty = parse_config("");
  REQUIRE(empty.ok());
  REQUIRE(empty.warnings.empty());
  REQUIRE(empty.config.appearance.font_size == Approx(14.0));
}

TEST_CASE("Config: unknown keys warn but do not fail", "[config][toml]") {
  const std::string toml = R"(
future_top = 1

[appearance]
font_size = 18
future_appearance = "x"

[terminal]
scrollback_lines = 1234
future_terminal = true

[shell]
respect_user_env = false
future_shell = []

[[profiles]]
name = "default"
future_profile_key = 5

[keybindings]
"F7" = "unknown.command"
)";
  const ConfigParseResult r = parse_config(toml);
  for (const auto& e : r.errors) INFO("error: " << e);
  REQUIRE(r.ok());
  REQUIRE(r.config.appearance.font_size == Approx(18.0));
  REQUIRE(r.config.terminal.scrollback_lines == 1234);
  REQUIRE_FALSE(r.config.shell.respect_user_env);
  REQUIRE(has_warning_containing(r, "unknown config key: future_top"));
  REQUIRE(has_warning_containing(r, "future_appearance"));
  REQUIRE(has_warning_containing(r, "future_terminal"));
  REQUIRE(has_warning_containing(r, "future_shell"));
  REQUIRE(has_warning_containing(r, "future_profile_key"));
  REQUIRE(has_warning_containing(r, "unknown command 'unknown.command'"));
  // The unknown command binding is still stored.
  REQUIRE(r.config.keybindings.at("F7") == "unknown.command");
}

TEST_CASE("Config: validation errors", "[config][toml]") {
  auto parse_err = [](const std::string& toml) {
    ConfigParseResult r = parse_config(toml);
    INFO("toml:\n" << toml);
    for (const auto& e : r.errors) INFO("error: " << e);
    REQUIRE_FALSE(r.ok());
    return r;
  };
  {
    const auto r = parse_err("this is [not toml");
    REQUIRE(has_error_containing(r, "TOML syntax error"));
  }
  parse_err("[appearance]\nfont_size = \"big\"\n");
  parse_err("[appearance]\nfont_size = 4\n");
  parse_err("[appearance]\nfont_size = 99\n");
  parse_err("[appearance]\nline_height = 0.1\n");
  parse_err("[appearance]\nopacity = 0.05\n");
  parse_err("[appearance]\nligatures = \"yes\"\n");
  parse_err("[appearance]\nunknown = 1\nfont_size = 100\n");  // warning + error; error dominates
  parse_err("appearance = 5\n");
  parse_err("[terminal]\nscrollback_lines = 1.5\n");
  parse_err("[terminal]\nscrollback_lines = -1\n");
  parse_err("[terminal]\ncursor_shape = \"beam\"\n");
  parse_err("[terminal]\nbell = 1\n");
  parse_err("[shell]\ndefault_profile = \"ghost\"\n");
  parse_err("[shell]\nrespect_user_env = \"no\"\n");
  parse_err("[[profiles]]\nshell = \"/bin/sh\"\n");  // missing name
  {
    const auto r = parse_err(
        "[[profiles]]\nname = \"dup\"\n[[profiles]]\nname = \"dup\"\n[shell]\ndefault_profile = "
        "\"dup\"\n");
    REQUIRE(has_error_containing(r, "duplicate profile"));
  }
  parse_err("profiles = []\n");
  parse_err("[[profiles]]\nname = \"a\"\nfont_size = 100\n");
  parse_err("[[profiles]]\nname = \"a\"\nargs = [1, 2]\n");
  parse_err("[[profiles]]\nname = \"a\"\nenv = { X = 5 }\n");
  parse_err("[keybindings]\n\"NotAKey+++\" = \"tab.new\"\n");
  parse_err("[keybindings]\n\"F5\" = \"\"\n");
  parse_err(
      "[keybindings]\n\"F5\" = \"tab.new\"\n\"Ctrl+K\" = \"tab.close\"\n\"Ctrl+K Ctrl+T\" = "
      "\"tab.new\"\n");
  parse_err("keybindings = 5\n");
}

TEST_CASE("Config: build_keybindings merges user overrides onto defaults", "[config][keys]") {
  Config c = Config::defaults();
  const Keybindings defaults = Keybindings::withDefaults();
  REQUIRE(build_keybindings(c).lookup(*KeySequence::parse("Ctrl+Shift+T")) ==
          std::optional<std::string>("tab.new"));
  REQUIRE(build_keybindings(c).size() == defaults.size());

  c.keybindings["Ctrl+Shift+T"] = "pane.splitRight";
  c.keybindings["F6"] = "tab.new";
  c.keybindings["Ctrl+K Ctrl+W"] = "tab.next";     // override existing chord
  c.keybindings["Ctrl+Shift+E F5"] = "pane.zoom";  // extend a default prefix
  c.keybindings["not a key"] = "tab.new";          // invalid: skipped + warning
  std::vector<std::string> warnings;
  const Keybindings kb = build_keybindings(c, &warnings);
  REQUIRE(kb.lookup(*KeySequence::parse("Ctrl+Shift+T")) ==
          std::optional<std::string>("pane.splitRight"));
  REQUIRE(kb.lookup(*KeySequence::parse("F6")) == std::optional<std::string>("tab.new"));
  REQUIRE(kb.lookup(*KeySequence::parse("Ctrl+K Ctrl+W")) ==
          std::optional<std::string>("tab.next"));
  REQUIRE(kb.lookup(*KeySequence::parse("Ctrl+Shift+E F5")) ==
          std::optional<std::string>("pane.zoom"));
  // The extended default binding was replaced by the longer chord.
  REQUIRE_FALSE(kb.lookup(*KeySequence::parse("Ctrl+Shift+E")).has_value());
  // Other defaults remain.
  REQUIRE(kb.lookup(*KeySequence::parse("Ctrl+Shift+P")) ==
          std::optional<std::string>("commandPalette.open"));
  REQUIRE(warnings.size() == 1);

  // A valid config round-trips keybindings through TOML and keeps them.
  c.keybindings.erase("not a key");
  const ConfigParseResult parsed = parse_config(c.to_toml());
  REQUIRE(parsed.ok());
  const Keybindings kb2 = build_keybindings(parsed.config);
  REQUIRE(kb2.lookup(*KeySequence::parse("Ctrl+Shift+T")) ==
          std::optional<std::string>("pane.splitRight"));
}

TEST_CASE("Config: file save is atomic and loadable", "[config][file]") {
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  const QString path = dir.path() + "/nested/dir/prism.toml";
  Config c = Config::defaults();
  REQUIRE(c.set_flat("appearance.font_size", "17.0"));
  c.appearance.theme = "nord";
  c.keybindings["F8"] = "tab.new";
  ProfileConfig work;
  work.name = "work";
  work.shell = "/bin/bash";
  c.profiles.push_back(work);
  REQUIRE(c.set_flat("shell.default_profile", "work"));

  QString err;
  REQUIRE(save_config_file(path, c, &err));
  REQUIRE(err.isEmpty());
  REQUIRE(QFile::exists(path));

  // Existing file is replaced atomically.
  Config c2 = c;
  REQUIRE(c2.set_flat("terminal.bell", "false"));
  REQUIRE(save_config_file(path, c2, &err));
  const ConfigParseResult* loaded = nullptr;
  const auto result = load_config_file(path, false, &err);
  REQUIRE(result.has_value());
  loaded = &*result;
  REQUIRE(loaded->ok());
  REQUIRE(loaded->config.get_flat("terminal.bell") == std::optional<std::string>("false"));
  REQUIRE(loaded->config.keybindings.at("F8") == "tab.new");
  REQUIRE(loaded->config.shell.default_profile == "work");

  // Missing file handling.
  const QString missing = dir.path() + "/missing.toml";
  const auto missing_default = load_config_file(missing, true, &err);
  REQUIRE(missing_default.has_value());
  REQUIRE(missing_default->ok());
  REQUIRE(missing_default->config.appearance.font_size == Approx(14.0));
  REQUIRE_FALSE(load_config_file(missing, false, &err).has_value());
  REQUIRE_FALSE(err.isEmpty());
}

TEST_CASE("ConfigStore: load, save, setKey and live reload with file watcher", "[config][watch]") {
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  const QString path = dir.path() + "/prism.toml";

  ConfigStore store;
  store.setDebounceMs(30);
  int changed_count = 0;
  int error_signals = 0;
  QObject::connect(&store, &ConfigStore::configChanged, [&]() { ++changed_count; });
  QObject::connect(&store, &ConfigStore::configErrorsChanged, [&]() { ++error_signals; });

  // Loading a missing file yields defaults, no errors, and watches the dir.
  REQUIRE(store.loadFile(path));
  REQUIRE(store.path() == QFileInfo(path).absoluteFilePath());
  REQUIRE(store.config().appearance.font_size == Approx(14.0));
  REQUIRE(store.errors().empty());
  REQUIRE(store.warnings().empty());

  // Saving creates the file and makes the config current.
  Config c = Config::defaults();
  c.appearance.theme = "dracula";
  c.appearance.font_size = 18.0;
  REQUIRE(store.saveFile(path, c));
  REQUIRE(QFile::exists(path));
  REQUIRE(store.config().appearance.theme == "dracula");
  REQUIRE(parse_config(read_text(path)).ok());

  // External edit (atomic replace through a temp file + rename) reloads live.
  changed_count = 0;
  Config edited = Config::defaults();
  edited.appearance.theme = "nord";
  edited.terminal.scrollback_lines = 4242;
  edited.keybindings["F9"] = "tab.new";
  const QByteArray edited_toml = QByteArray::fromStdString(edited.to_toml());
  {
    const QString tmp = dir.path() + "/prism.toml.tmp";
    write_text(tmp, edited_toml.toStdString());
    REQUIRE(std::rename(tmp.toStdString().c_str(), path.toStdString().c_str()) == 0);
  }
  REQUIRE(wait_until([&] { return store.config().terminal.scrollback_lines == 4242; }));
  REQUIRE(store.config().appearance.theme == "nord");
  REQUIRE(store.config().keybindings.at("F9") == "tab.new");
  REQUIRE(store.errors().empty());
  REQUIRE(changed_count >= 1);

  // In-place write (same inode) also triggers reload.
  Config edited2 = edited;
  edited2.appearance.font_size = 21.0;
  write_text(path, edited2.to_toml());
  REQUIRE(wait_until([&] { return store.config().appearance.font_size == Approx(21.0); }));

  // Invalid external edit reports errors, keeps the last good config.
  error_signals = 0;
  const std::string bad = "[appearance]\nfont_size = \"huge\"\n";
  write_text(path, bad);
  REQUIRE(wait_until([&] { return !store.errors().empty(); }));
  REQUIRE(store.config().appearance.font_size == Approx(21.0));
  REQUIRE(error_signals >= 1);
  REQUIRE(store.errorList().size() == static_cast<qsizetype>(store.errors().size()));
  REQUIRE(store.reload() == false);

  // Fixing the file clears errors and applies the new config.
  Config fixed = Config::defaults();
  fixed.appearance.theme = "one-light";
  std::string fixed_toml = fixed.to_toml();
  fixed_toml += "\n[future]\nunknown_option = true\n";  // unknown key warning, not an error
  write_text(path, fixed_toml);
  REQUIRE(wait_until([&] { return store.config().appearance.theme == "one-light"; }));
  REQUIRE(wait_until([&] { return store.errors().empty(); }));
  REQUIRE(store.warnings().size() == 1);
  REQUIRE(store.warningList()[0].contains("unknown config key"));

  // setKey validates, writes the file and updates the live config.
  QString err;
  REQUIRE_FALSE(store.setKey("appearance.font_size", "999", &err));
  REQUIRE_FALSE(err.isEmpty());
  REQUIRE(store.config().appearance.font_size == Approx(14.0));
  REQUIRE(store.setKey("appearance.font_size", "16.0", &err));
  REQUIRE(err.isEmpty());
  REQUIRE(store.config().appearance.font_size == Approx(16.0));
  const ConfigParseResult on_disk = parse_config(read_text(path));
  REQUIRE(on_disk.ok());
  REQUIRE(on_disk.config.appearance.font_size == Approx(16.0));

  // Deleting the file falls back to defaults but keeps watching.
  REQUIRE(QFile::remove(path));
  REQUIRE(wait_until([&] { return store.config().appearance.theme == "prism-dark"; }));
  REQUIRE(store.errors().empty());

  // Recreating the file applies it live again.
  Config recreated = Config::defaults();
  recreated.appearance.theme = "everforest-dark";
  write_text(path, recreated.to_toml());
  REQUIRE(wait_until([&] { return store.config().appearance.theme == "everforest-dark"; }));
}

TEST_CASE("ConfigStore: loadText keeps last good config on invalid TOML", "[config]") {
  ConfigStore store;
  REQUIRE(store.loadText("[terminal]\nscrollback_lines = 777\n"));
  REQUIRE(store.config().terminal.scrollback_lines == 777);
  REQUIRE(store.errors().empty());
  REQUIRE_FALSE(store.loadText("[terminal]\nscrollback_lines = \"many\"\n"));
  REQUIRE_FALSE(store.errors().empty());
  REQUIRE(store.config().terminal.scrollback_lines == 777);  // unchanged
  // Unknown keys warn but load.
  REQUIRE(store.loadText("[terminal]\nscrollback_lines = 888\n[future]\nx = 1\n"));
  REQUIRE(store.config().terminal.scrollback_lines == 888);
  REQUIRE(store.errors().empty());
  REQUIRE(store.warnings().size() == 1);
}

TEST_CASE("Config: default_config_path follows XDG_CONFIG_HOME", "[config]") {
  const QByteArray old = qgetenv("XDG_CONFIG_HOME");
  qputenv("XDG_CONFIG_HOME", QByteArray("/tmp/prism-config-test"));
  REQUIRE(default_config_path() == QStringLiteral("/tmp/prism-config-test/prism/prism.toml"));
  qunsetenv("XDG_CONFIG_HOME");
  REQUIRE(default_config_path().endsWith(QStringLiteral("/.config/prism/prism.toml")));
  if (!old.isEmpty()) qputenv("XDG_CONFIG_HOME", old);
}

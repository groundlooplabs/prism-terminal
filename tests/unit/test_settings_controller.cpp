// SPDX-License-Identifier: MIT
// SettingsController tests (T5.4/T5.5): schema values, theme gallery/editor,
// profiles, keybinding conflict detection and raw TOML editing.
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <fstream>
#include <string>

#include "prism/app/settings_controller.hpp"
#include "prism/config/config.hpp"
#include "prism/theme/theme.hpp"

using namespace prism::app;
using namespace prism::config;

namespace {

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
}

struct EnvGuard {
  QByteArray old;
  EnvGuard(const char* name, const QByteArray& value) : name_(name) {
    old = qgetenv(name);
    qputenv(name, value);
  }
  ~EnvGuard() {
    if (old.isEmpty()) qunsetenv(name_.constData());
    else qputenv(name_.constData(), old);
  }
  QByteArray name_;
};

}  // namespace

TEST_CASE("SettingsController: schema values persist to prism.toml", "[settings]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString path = tmp.path() + "/prism.toml";
  EnvGuard xdg("XDG_CONFIG_HOME", (tmp.path() + "/config").toUtf8());
  ConfigStore store;
  REQUIRE(store.loadFile(path));
  SettingsController sc(&store);

  const QVariantList schema = sc.schema();
  REQUIRE(schema.size() == 21);
  const QVariantMap values = sc.values();
  REQUIRE(values.size() == 21);
  REQUIRE(values.value("appearance.font_size").toString() == "14.0");
  REQUIRE(values.value("terminal.cursor_shape").toString() == "block");

  int revision_changes = 0;
  QObject::connect(&sc, &SettingsController::revisionChanged, [&] { ++revision_changes; });
  REQUIRE(sc.setValue("appearance.font_size", 16.5));
  REQUIRE(store.config().appearance.font_size == Approx(16.5));
  REQUIRE(sc.values().value("appearance.font_size").toString() == "16.5");
  REQUIRE(revision_changes >= 1);
  REQUIRE(sc.setValue("appearance.blur", true));
  REQUIRE(sc.values().value("appearance.blur").toString() == "true");
  REQUIRE(sc.setValue("terminal.cursor_shape", "bar"));
  REQUIRE(sc.setValue("terminal.scrollback_lines", 5000));
  REQUIRE(sc.setValue("appearance.theme", "nord"));
  REQUIRE(sc.lastError().isEmpty());

  // Invalid updates are rejected with an error and do not persist.
  REQUIRE_FALSE(sc.setValue("appearance.font_size", 2));
  REQUIRE_FALSE(sc.lastError().isEmpty());
  REQUIRE(store.config().appearance.font_size == Approx(16.5));
  REQUIRE_FALSE(sc.setValue("terminal.cursor_shape", "beam"));
  REQUIRE_FALSE(sc.setValue("no.such.key", "x"));

  // Persisted content matches.
  const auto on_disk = parse_config(read_text(path));
  REQUIRE(on_disk.ok());
  REQUIRE(on_disk.config.appearance.font_size == Approx(16.5));
  REQUIRE(on_disk.config.terminal.cursor_shape == "bar");
  REQUIRE(on_disk.config.appearance.theme == "nord");

  // Theme gallery listing.
  const QVariantList themes = sc.themes();
  REQUIRE(themes.size() == 16);
  bool found_nord = false;
  for (const QVariant& v : themes) {
    const QVariantMap m = v.toMap();
    if (m.value("name").toString() == "nord") {
      found_nord = true;
      REQUIRE(m.value("swatches").toList().size() == 16);
      REQUIRE_FALSE(m.value("background").toString().isEmpty());
    }
  }
  REQUIRE(found_nord);

  // Fonts and shells.
  const QVariantList fonts = sc.fontFamilies();
  REQUIRE_FALSE(fonts.isEmpty());
  REQUIRE(fonts.first().toString() == "monospace");
  const QVariantList shells = sc.shells();
  REQUIRE(shells.first().toString().isEmpty());
  REQUIRE(shells.size() >= 2);
}

TEST_CASE("SettingsController: profile editor operations", "[settings]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString path = tmp.path() + "/prism.toml";
  ConfigStore store;
  REQUIRE(store.loadFile(path));
  SettingsController sc(&store);

  REQUIRE(sc.profileNames() == QStringList{"default"});
  REQUIRE(sc.profiles().size() == 1);
  REQUIRE(sc.addProfile("work"));
  REQUIRE(store.config().profiles.size() == 2);
  REQUIRE(store.config().profiles[1].name == "work");
  REQUIRE_FALSE(sc.addProfile("work"));
  REQUIRE_FALSE(sc.lastError().isEmpty());
  REQUIRE_FALSE(sc.addProfile("  "));

  QVariantMap fields;
  fields["shell"] = "/bin/bash";
  fields["args"] = "-l -i";
  fields["env"] = "A=1\nB=two words";
  fields["cwd"] = tmp.path();
  fields["login_shell"] = true;
  fields["theme"] = "nord";
  fields["font_family"] = "Fira Code";
  fields["font_size"] = "13.5";
  REQUIRE(sc.updateProfile(1, fields));
  const auto& p = store.config().profiles[1];
  REQUIRE(p.shell == "/bin/bash");
  REQUIRE(p.args == (std::vector<std::string>{"-l", "-i"}));
  REQUIRE(p.env == (std::vector<std::pair<std::string, std::string>>{{"A", "1"},
                                                                     {"B", "two words"}}));
  REQUIRE(p.cwd == tmp.path().toStdString());
  REQUIRE(p.login_shell);
  REQUIRE(p.theme == "nord");
  REQUIRE(p.font_family == "Fira Code");
  REQUIRE(p.font_size == Approx(13.5));
  // Persisted to disk.
  const auto on_disk = parse_config(read_text(path));
  REQUIRE(on_disk.ok());
  REQUIRE(on_disk.config.profiles[1].shell == "/bin/bash");

  // Invalid edits.
  REQUIRE_FALSE(sc.updateProfile(1, QVariantMap{{"env", "NOEQUALS"}}));
  REQUIRE_FALSE(sc.lastError().isEmpty());
  REQUIRE_FALSE(sc.updateProfile(1, QVariantMap{{"font_size", "200"}}));
  REQUIRE_FALSE(sc.updateProfile(5, QVariantMap{}));
  REQUIRE(store.config().profiles[1].shell == "/bin/bash");

  // Default profile switch and removal.
  REQUIRE(sc.setValue("shell.default_profile", "work"));
  REQUIRE(store.config().shell.default_profile == "work");
  REQUIRE(sc.removeProfile(1));
  REQUIRE(store.config().profiles.size() == 1);
  REQUIRE(store.config().shell.default_profile == "default");
  REQUIRE_FALSE(sc.removeProfile(0));  // last profile cannot be removed
  REQUIRE_FALSE(sc.lastError().isEmpty());
}

TEST_CASE("SettingsController: keybindings editor with conflict detection", "[settings]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString path = tmp.path() + "/prism.toml";
  ConfigStore store;
  REQUIRE(store.loadFile(path));
  SettingsController sc(&store);

  const QVariantList list = sc.keybindings();
  REQUIRE(list.size() == static_cast<int>(Keybindings::builtin_commands().size()));
  QVariantMap tab_new;
  for (const QVariant& v : list) {
    if (v.toMap().value("id").toString() == "tab.new") tab_new = v.toMap();
  }
  REQUIRE(tab_new.value("sequence").toString().contains("Ctrl+Shift+T"));
  REQUIRE_FALSE(tab_new.value("custom").toBool());
  REQUIRE(sc.defaultKeybinding("tab.new").contains("Ctrl+Shift+T"));

  // Override a default binding (Ctrl+Shift+E normally splits a pane right).
  REQUIRE(sc.setKeybinding("tab.close", "Ctrl+Shift+E"));
  REQUIRE(store.config().keybindings.count("Ctrl+Shift+E") == 1);
  for (const QVariant& v : sc.keybindings()) {
    if (v.toMap().value("id").toString() == "tab.close") {
      REQUIRE(v.toMap().value("sequence").toString().contains("Ctrl+Shift+E"));
      REQUIRE(v.toMap().value("custom").toBool());
    }
    if (v.toMap().value("id").toString() == "pane.splitRight") {
      REQUIRE_FALSE(v.toMap().value("sequence").toString().contains("Ctrl+Shift+E"));
    }
  }
  const Keybindings active = build_keybindings(store.config());
  REQUIRE(active.lookup(*KeySequence::parse("Ctrl+Shift+E")) ==
          std::optional<std::string>("tab.close"));

  // Reset restores the default binding for tab.close and pane.splitRight.
  REQUIRE(sc.setKeybinding("tab.close", ""));
  REQUIRE(store.config().keybindings.count("Ctrl+Shift+E") == 0);
  const Keybindings restored = build_keybindings(store.config());
  REQUIRE(restored.lookup(*KeySequence::parse("Ctrl+Shift+E")) ==
          std::optional<std::string>("pane.splitRight"));
  REQUIRE(restored.lookup(*KeySequence::parse("Ctrl+Shift+W")) ==
          std::optional<std::string>("pane.close"));

  REQUIRE(sc.setKeybinding("tab.new", "F6"));
  REQUIRE(store.config().keybindings.at("F6") == "tab.new");
  REQUIRE(build_keybindings(store.config()).lookup(*KeySequence::parse("F6")) ==
          std::optional<std::string>("tab.new"));

  // Conflict between two user bindings.
  REQUIRE_FALSE(sc.setKeybinding("tab.close", "F6"));
  REQUIRE(sc.lastError().contains("already bound to tab.new"));
  REQUIRE(store.config().keybindings.count("F6") == 1);

  // Invalid sequence / unknown command.
  REQUIRE_FALSE(sc.setKeybinding("tab.close", "NotAKey++"));
  REQUIRE_FALSE(sc.lastError().isEmpty());
  REQUIRE_FALSE(sc.setKeybinding("no.such.command", "F7"));
  REQUIRE_FALSE(sc.lastError().isEmpty());

  // Chord override + prefix conflict among user bindings.
  REQUIRE(sc.setKeybinding("tab.next", "Ctrl+K Ctrl+T"));
  REQUIRE(store.config().keybindings.at("Ctrl+K Ctrl+T") == "tab.next");
  REQUIRE_FALSE(sc.setKeybinding("tab.prev", "Ctrl+K"));
  REQUIRE_FALSE(sc.lastError().isEmpty());
  REQUIRE(store.config().keybindings.count("Ctrl+K") == 0);

  // Resetting tab.new removes F6.
  REQUIRE(sc.setKeybinding("tab.new", ""));
  REQUIRE(store.config().keybindings.count("F6") == 0);
  REQUIRE(build_keybindings(store.config()).lookup(*KeySequence::parse("F6")) == std::nullopt);
}

TEST_CASE("SettingsController: raw TOML editor validates, warns and reloads", "[settings]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  const QString path = tmp.path() + "/prism.toml";
  ConfigStore store;
  REQUIRE(store.loadFile(path));
  SettingsController sc(&store);

  REQUIRE(sc.rawToml().contains(QStringLiteral("[appearance]")));

  const std::string with_warning =
      "[appearance]\nfont_size = 17.0\nunknown_option = true\n\n"
      "[terminal]\nscrollback_lines = 3210\n";
  REQUIRE(sc.applyRawToml(QString::fromStdString(with_warning)));
  REQUIRE(store.config().appearance.font_size == Approx(17.0));
  REQUIRE(store.config().terminal.scrollback_lines == 3210);
  // The warning is reported to the UI; canonical persistence drops the
  // unknown key, so reloading the saved file is warning-free.
  REQUIRE(store.warnings().empty());
  REQUIRE(sc.lastInfo().contains("1 warning"));
  REQUIRE(sc.rawToml().contains("unknown_option") == false);

  // Invalid TOML / invalid values are rejected; configuration unchanged.
  REQUIRE_FALSE(sc.applyRawToml(QStringLiteral("this = [broken")));
  REQUIRE_FALSE(sc.lastError().isEmpty());
  REQUIRE_FALSE(sc.applyRawToml(QStringLiteral(
      "[appearance]\nfont_size = 999\n")));
  REQUIRE_FALSE(sc.lastError().isEmpty());
  REQUIRE(store.config().appearance.font_size == Approx(17.0));
  REQUIRE(sc.rawToml().contains(QStringLiteral("font_size = 17.0")));

  // External edit + reloadFromDisk.
  const std::string external =
      "[appearance]\nfont_size = 19.0\n\n[terminal]\nscrollback_lines = 4321\n";
  write_text(path, external);
  REQUIRE(sc.reloadFromDisk());
  REQUIRE(store.config().appearance.font_size == Approx(19.0));
  REQUIRE(store.config().terminal.scrollback_lines == 4321);

  // Invalid external edit: reload fails with error, last good config stays.
  write_text(path, "[terminal]\nscrollback_lines = -5\n");
  REQUIRE_FALSE(sc.reloadFromDisk());
  REQUIRE_FALSE(sc.lastError().isEmpty());
  REQUIRE(store.config().terminal.scrollback_lines == 4321);
}

TEST_CASE("SettingsController: theme editor fields, export and save", "[settings][theme]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  EnvGuard xdg("XDG_CONFIG_HOME", (tmp.path() + "/config").toUtf8());
  const QString path = tmp.path() + "/prism.toml";
  ConfigStore store;
  REQUIRE(store.loadFile(path));
  SettingsController sc(&store);

  QVariantMap fields = sc.themeFields("prism-dark");
  REQUIRE(fields.value("name").toString() == "prism-dark");
  REQUIRE(fields.value("foreground").toString() == "#e5e5e5");
  REQUIRE(fields.value("background").toString() == "#121216");
  REQUIRE(fields.value("swatches").toList().size() == 16);

  // Live edit fields.
  fields["name"] = "my-custom";
  fields["background"] = "#0a0a0a";
  fields["foreground"] = "#f0f0f0";
  fields["cursor"] = "#ffcc00";
  fields["selection_bg"] = "#223344";
  fields["selection_fg"] = "#ffffff";
  QVariantList sw = fields.value("swatches").toList();
  sw[1] = "#010203";
  sw[4] = "#445566";
  fields["swatches"] = sw;

  const QString toml = sc.themeToToml(fields);
  REQUIRE(sc.lastError().isEmpty());
  REQUIRE(toml.contains(QStringLiteral("name = \"my-custom\"")));
  REQUIRE(toml.contains(QStringLiteral("background = \"#0a0a0a\"")));
  REQUIRE(toml.contains(QStringLiteral("color1 = \"#010203\"")));
  REQUIRE(toml.contains(QStringLiteral("color4 = \"#445566\"")));
  REQUIRE(toml.contains(QStringLiteral("light = false")));

  // Invalid color rejected.
  QVariantMap bad = fields;
  bad["background"] = QStringLiteral("not-a-color");
  REQUIRE(sc.themeToToml(bad).isEmpty());
  REQUIRE_FALSE(sc.lastError().isEmpty());
  REQUIRE_FALSE(sc.saveTheme(bad));

  // Save to custom themes directory.
  REQUIRE(sc.saveTheme(fields));
  REQUIRE(sc.lastError().isEmpty());
  const QString theme_file = QString::fromStdString(prism::theme::custom_themes_dir()) + "/my-custom.toml";
  REQUIRE(QFile::exists(theme_file));
  const auto loaded = prism::theme::find_theme("my-custom");
  REQUIRE(loaded.has_value());
  REQUIRE(loaded->name == "my-custom");
  REQUIRE(prism::theme::color_hex(loaded->bg) == "#0a0a0a");
  REQUIRE(prism::theme::color_hex(loaded->palette[1]) == "#010203");
  REQUIRE(prism::theme::color_hex(loaded->palette[4]) == "#445566");

  // Theme gallery now includes the custom theme.
  const QVariantList themes = sc.themes();
  REQUIRE(themes.size() == 17);
  bool found = false;
  for (const QVariant& v : themes) {
    if (v.toMap().value("name").toString() == "my-custom") found = true;
  }
  REQUIRE(found);

  // Apply the custom theme through the schema value.
  REQUIRE(sc.setValue("appearance.theme", "my-custom"));
  REQUIRE(store.config().appearance.theme == "my-custom");
  REQUIRE(sc.themeFields("my-custom").value("background").toString() == "#0a0a0a");
  REQUIRE_FALSE(sc.themeFields("does-not-exist").value("name").toString().isEmpty());
}

TEST_CASE("SettingsController: custom themes override bundled themes by name", "[settings][theme]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  EnvGuard xdg("XDG_CONFIG_HOME", (tmp.path() + "/config").toUtf8());
  const QString path = tmp.path() + "/prism.toml";
  ConfigStore store;
  REQUIRE(store.loadFile(path));
  SettingsController sc(&store);

  // Editing a bundled theme and keeping its name must apply the edit.
  QVariantMap fields = sc.themeFields("prism-dark");
  REQUIRE(fields.value("selection_bg").toString() == fields.value("selection").toString());
  fields["background"] = "#010101";
  fields["foreground"] = "#fefefe";
  REQUIRE(sc.saveTheme(fields));
  REQUIRE(sc.lastError().isEmpty());
  const auto loaded = prism::theme::find_theme("prism-dark");
  REQUIRE(loaded.has_value());
  REQUIRE(prism::theme::color_hex(loaded->bg) == "#010101");
  REQUIRE(prism::theme::color_hex(loaded->fg) == "#fefefe");

  // The gallery has no duplicate entry; the custom override replaces it.
  int count = 0;
  for (const QVariant& v : sc.themes()) {
    if (v.toMap().value("name").toString() == "prism-dark") {
      ++count;
      REQUIRE(v.toMap().value("background").toString() == "#010101");
    }
  }
  REQUIRE(count == 1);
  REQUIRE(sc.themes().size() == static_cast<int>(prism::theme::Theme::bundled().size()));

  // Applying the edited name keeps the custom color in the active theme.
  REQUIRE(sc.setValue("appearance.theme", "prism-dark"));
  REQUIRE(prism::theme::color_hex(prism::theme::find_theme("prism-dark")->bg) == "#010101");
}

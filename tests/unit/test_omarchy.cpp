// SPDX-License-Identifier: MIT
// Omarchy integration tests (T7.1): path discovery, colors.toml mapping live
// reload, font following and enable/disable lifecycle.
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>

#include <functional>

#include "prism/app/omarchy.hpp"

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

bool wait_until(const std::function<bool()>& pred, int timeout_ms = 3000) {
  QElapsedTimer timer;
  timer.start();
  while (!pred()) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    if (timer.elapsed() > timeout_ms) return false;
    QThread::msleep(2);
  }
  QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
  return true;
}

void write_file(const QString& path, const QByteArray& content) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  REQUIRE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
  f.write(content);
  f.close();
}

QByteArray colors_text(const char* bg, const char* fg, const char* red = "#ff0000") {
  return QByteArray("mode = \"dark\"\nbackground = \"") + bg + "\"\nforeground = \"" + fg +
         "\"\nred = \"" + red + "\"\naccent = \"#00aaff\"\n";
}

}  // namespace

TEST_CASE("Omarchy: theme file discovery order", "[omarchy]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  EnvGuard home("HOME", (tmp.path() + "/home").toUtf8());
  EnvGuard state("XDG_STATE_HOME", (tmp.path() + "/state").toUtf8());
  EnvGuard config("XDG_CONFIG_HOME", (tmp.path() + "/config").toUtf8());
  EnvGuard override_path("PRISM_OMARCHY_THEME", QByteArray());
  QDir().mkpath(tmp.path() + "/home");
  REQUIRE(OmarchyIntegration::locateThemeFile().isEmpty());

  const QString state_file = tmp.path() + "/state/omarchy/current/theme/colors.toml";
  const QString legacy_state = tmp.path() + "/home/.local/state/omarchy/current/theme/colors.toml";
  const QString config_file = tmp.path() + "/config/omarchy/current/theme/colors.toml";
  const QString legacy_config = tmp.path() + "/home/.config/omarchy/current/theme/colors.toml";

  write_file(legacy_config, colors_text("#111111", "#eeeeee"));
  REQUIRE(OmarchyIntegration::locateThemeFile() == legacy_config);
  write_file(config_file, colors_text("#222222", "#dddddd"));
  REQUIRE(OmarchyIntegration::locateThemeFile() == config_file);
  write_file(legacy_state, colors_text("#333333", "#cccccc"));
  REQUIRE(OmarchyIntegration::locateThemeFile() == legacy_state);
  write_file(state_file, colors_text("#1a1b26", "#a9b1d6"));
  REQUIRE(OmarchyIntegration::locateThemeFile() == state_file);

  {
    EnvGuard explicit_file("PRISM_OMARCHY_THEME", "/tmp/custom/colors.toml");
    REQUIRE(OmarchyIntegration::locateThemeFile() == "/tmp/custom/colors.toml");
  }
  REQUIRE(OmarchyIntegration::locateThemeFile() == state_file);
}

TEST_CASE("Omarchy: watches colors.toml and font live, applies and disables",
          "[omarchy]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  EnvGuard home("HOME", (tmp.path() + "/home").toUtf8());
  EnvGuard config("XDG_CONFIG_HOME", (tmp.path() + "/config").toUtf8());
  EnvGuard state("XDG_STATE_HOME", (tmp.path() + "/state").toUtf8());
  EnvGuard override_path("PRISM_OMARCHY_THEME", QByteArray());
  QDir().mkpath(tmp.path() + "/home");
  QDir().mkpath(tmp.path() + "/config/fontconfig");

  const QString theme_file = tmp.path() + "/theme/colors.toml";
  write_file(theme_file, colors_text("#1a1b26", "#a9b1d6"));

  OmarchyIntegration om;
  QString font = "Test Mono";
  om.setFontQueryForTest([&] { return font; });
  om.setThemeFile(theme_file);
  int theme_events = 0;
  int font_events = 0;
  int enabled_events = 0;
  QObject::connect(&om, &OmarchyIntegration::themeChanged, [&] { ++theme_events; });
  QObject::connect(&om, &OmarchyIntegration::fontFamilyChanged, [&] { ++font_events; });
  QObject::connect(&om, &OmarchyIntegration::enabledChanged, [&] { ++enabled_events; });

  REQUIRE_FALSE(om.isEnabled());
  REQUIRE_FALSE(om.reload());  // disabled: no-op
  REQUIRE(om.theme() == std::nullopt);

  om.setEnabled(true);
  REQUIRE(om.isEnabled());
  REQUIRE(enabled_events == 1);
  REQUIRE(theme_events == 1);
  REQUIRE(font_events == 1);
  REQUIRE(om.theme().has_value());
  REQUIRE(om.theme()->name == "omarchy");
  REQUIRE(prism::theme::color_hex(om.theme()->bg) == "#1a1b26");
  REQUIRE(prism::theme::color_hex(om.theme()->fg) == "#a9b1d6");
  REQUIRE(prism::theme::color_hex(om.theme()->palette[1]) == "#ff0000");
  REQUIRE(prism::theme::color_hex(om.theme()->ui_accent) == "#00aaff");
  REQUIRE(om.fontFamily() == "Test Mono");

  // Rewriting colors.toml triggers the watcher + debounce and updates live.
  write_file(theme_file, colors_text("#0a0a0a", "#f0f0f0", "#00ff00"));
  REQUIRE(wait_until([&] {
    return om.theme().has_value() && prism::theme::color_hex(om.theme()->bg) == "#0a0a0a";
  }));
  REQUIRE(theme_events == 2);
  REQUIRE(font_events == 1);  // font unchanged
  REQUIRE(prism::theme::color_hex(om.theme()->fg) == "#f0f0f0");
  REQUIRE(prism::theme::color_hex(om.theme()->palette[1]) == "#00ff00");

  // Font change followed live via the watched fontconfig directory.
  font = "Live Mono";
  write_file(tmp.path() + "/config/fontconfig/fonts.conf", "<fontconfig/>");
  REQUIRE(wait_until([&] { return om.fontFamily() == "Live Mono"; }));
  REQUIRE(font_events == 2);
  REQUIRE(theme_events == 2);
  REQUIRE(om.reload());
  REQUIRE(font_events == 2);
  REQUIRE(theme_events == 2);

  // Invalid replacement keeps the last good theme and reports failure.
  write_file(theme_file, "background = \"#000000\"\n");
  REQUIRE(wait_until([&] { return om.reload() == false; }));
  REQUIRE(om.theme().has_value());
  REQUIRE(prism::theme::color_hex(om.theme()->bg) == "#0a0a0a");

  // Disabling stops watching and clears the current theme/font.
  om.setEnabled(false);
  REQUIRE_FALSE(om.isEnabled());
  REQUIRE(enabled_events == 2);
  REQUIRE_FALSE(om.theme().has_value());
  REQUIRE(om.fontFamily().isEmpty());
  const int theme_after_disable = theme_events;
  write_file(theme_file, colors_text("#222222", "#dddddd"));
  QThread::msleep(250);
  QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  REQUIRE(theme_events == theme_after_disable);
  REQUIRE_FALSE(om.reload());
}

TEST_CASE("Omarchy: env switch and default font query", "[omarchy]") {
  {
    EnvGuard env("PRISM_OMARCHY", "1");
    REQUIRE(OmarchyIntegration::envEnabled());
  }
  {
    EnvGuard env("PRISM_OMARCHY", "true");
    REQUIRE(OmarchyIntegration::envEnabled());
  }
  {
    EnvGuard env("PRISM_OMARCHY", "0");
    REQUIRE_FALSE(OmarchyIntegration::envEnabled());
  }
  {
    EnvGuard env("PRISM_OMARCHY", QByteArray());
    const QString font = OmarchyIntegration::queryMonospaceFont();
    // fc-match should exist on Linux CI/dev machines; when present, the first
    // family is non-empty and has no comma-separated alias suffix.
    if (!font.isEmpty()) {
      REQUIRE_FALSE(font.contains(','));
      REQUIRE(font == font.trimmed());
    }
  }
}

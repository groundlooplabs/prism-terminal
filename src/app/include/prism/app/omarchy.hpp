// SPDX-License-Identifier: MIT
// Prism app — optional Omarchy integration (PLAN.md T7.1).
//
// Watches the active Omarchy theme colors.toml (state/config paths) and the
// Omarchy monospace font (fontconfig / fc-match), emitting change signals so
// the app can apply the mapped Prism theme and font live. Disabled by default;
// enable via `[omarchy] enabled = true` in prism.toml or PRISM_OMARCHY=1 /
// PRISM_OMARCHY_THEME=/path/to/colors.toml.
#pragma once

#include <QObject>
#include <QString>

#include <functional>
#include <optional>

#include "prism/theme/theme.hpp"

class QFileSystemWatcher;
class QTimer;

namespace prism::app {

class OmarchyIntegration : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool enabled READ isEnabled WRITE setEnabled NOTIFY enabledChanged)
  Q_PROPERTY(QString themeFile READ themeFile NOTIFY themeFileChanged)
  Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY fontFamilyChanged)

 public:
  explicit OmarchyIntegration(QObject* parent = nullptr);

  /// Override the colors.toml path (tests / advanced configuration). Does not
  /// enable the integration by itself.
  void setThemeFile(const QString& path);
  QString themeFile() const { return theme_file_; }

  bool isEnabled() const { return enabled_; }
  void setEnabled(bool enabled);

  /// Last successfully imported Omarchy theme (nullopt until loaded/failed).
  const std::optional<theme::Theme>& theme() const { return theme_; }
  QString fontFamily() const { return font_family_; }

  /// Re-read colors.toml and query the monospace font now. Returns true when a
  /// theme was loaded. Emits themeChanged()/fontFamilyChanged() on changes.
  Q_INVOKABLE bool reload();

  /// Inject a font query function (unit tests). Default runs `fc-match`.
  void setFontQueryForTest(std::function<QString()> query);

  /// First existing Omarchy colors.toml:
  /// $PRISM_OMARCHY_THEME, $XDG_STATE_HOME/omarchy/current/theme/colors.toml,
  /// ~/.local/state/..., $XDG_CONFIG_HOME/omarchy/current/theme/colors.toml,
  /// ~/.config/omarchy/current/theme/colors.toml.
  static QString locateThemeFile();
  /// First family from `fc-match monospace` (same source Omarchy uses).
  static QString queryMonospaceFont();
  /// True when PRISM_OMARCHY is truthy (1/true/yes/on).
  static bool envEnabled();

 signals:
  void enabledChanged();
  void themeFileChanged();
  void themeChanged();
  void fontFamilyChanged();

 private:
  void scheduleReload();
  void setupWatchers();

  QFileSystemWatcher* watcher_ = nullptr;
  QTimer* debounce_ = nullptr;
  QString theme_file_;
  bool enabled_ = false;
  std::optional<theme::Theme> theme_;
  QString font_family_;
  std::function<QString()> font_query_;
};

}  // namespace prism::app

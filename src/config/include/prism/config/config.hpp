// SPDX-License-Identifier: MIT
// Prism config — prism.toml data model, schema, validation, atomic save and
// live file-watch reload (PLAN.md §3, T5.1).
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "prism/config/keybindings.hpp"

class QFileSystemWatcher;
class QTimer;

namespace prism::config {

struct AppearanceConfig {
  std::string theme = "prism-dark";
  std::string font_family = "monospace";
  double font_size = 14.0;
  double line_height = 1.15;
  bool ligatures = true;
  double padding = 10.0;
  double opacity = 1.0;
  /// Terminal background alpha (0.1–1.0): text stays fully opaque while the
  /// pane background (and thus the desktop behind it) shows through.
  double background_opacity = 1.0;
  /// Scale factor applied to the entire UI (0.5–3.0, 1.0 = 100%).
  double ui_scale = 1.0;
  bool blur = false;
  bool reduce_motion = false;
};

struct TerminalConfig {
  int scrollback_lines = 10000;
  std::string cursor_shape = "block";  ///< block | underline | bar
  bool cursor_blink = true;
  bool copy_on_select = false;
  bool confirm_multiline_paste = true;
  bool bell = true;
};

struct ShellConfig {
  bool integration = true;
  bool respect_user_env = true;
  std::string default_profile = "default";
};

struct ProfileConfig {
  std::string name;
  std::string shell;  ///< empty = auto-detect ($SHELL / passwd / /bin/sh)
  std::vector<std::string> args;
  std::vector<std::pair<std::string, std::string>> env;
  std::string cwd;
  bool login_shell = false;
  std::string theme;       ///< per-profile theme override (empty = global)
  std::string font_family; ///< per-profile font override (empty = global)
  double font_size = 0.0;  ///< 0 = use global
};

struct OmarchyConfig {
  bool enabled = false;  ///< follow Omarchy theme colors.toml and font live
};

struct Config {
  AppearanceConfig appearance;
  OmarchyConfig omarchy;
  TerminalConfig terminal;
  ShellConfig shell;
  std::vector<ProfileConfig> profiles;
  /// User keybinding overrides: key sequence string ("Ctrl+Shift+T") -> command id.
  std::map<std::string, std::string> keybindings;

  /// Embedded defaults (including a "default" profile).
  static Config defaults();

  /// Serialize to canonical TOML.
  std::string to_toml() const;

  /// Flat schema key access (used by the settings GUI and TOML validation),
  /// e.g. "appearance.font_size", "terminal.scrollback_lines".
  std::optional<std::string> get_flat(const std::string& key) const;
  bool set_flat(const std::string& key, const std::string& value,
                std::string* error = nullptr);
};

struct SchemaEntry {
  std::string key;          ///< "appearance.theme"
  std::string type;         ///< "bool" | "int" | "double" | "enum" | "string"
  std::string category;     ///< "Appearance" | "Terminal" | "Shell"
  std::string description;
  std::string default_value;
  double min = 0.0;
  double max = 0.0;
  bool has_range = false;
  std::vector<std::string> allowed;  ///< enum values
};

/// Every editable scalar config key (T5.1/T5.4 contract).
const std::vector<SchemaEntry>& config_schema();

struct ConfigParseResult {
  Config config;
  std::vector<std::string> warnings;  ///< unknown keys etc. (non-fatal)
  std::vector<std::string> errors;    ///< validation / parse errors

  bool ok() const { return errors.empty(); }
};

/// Parse TOML and validate against the schema. Unknown keys are warnings.
ConfigParseResult parse_config(std::string_view toml);

/// Default config path: $XDG_CONFIG_HOME/prism/prism.toml
/// (~/.config/prism/prism.toml).
QString default_config_path();

/// Merge defaults with Config::keybindings overrides. Invalid user entries
/// are skipped with a warning.
Keybindings build_keybindings(const Config& config, std::vector<std::string>* warnings = nullptr);

/// Validate + atomically write `config` to `path` (creates parent dirs).
bool save_config_file(const QString& path, const Config& config, QString* error = nullptr);
/// Read and parse a config file; returns nullopt + error on unreadable file.
/// A missing file yields defaults with no error when missing_is_default.
std::optional<ConfigParseResult> load_config_file(const QString& path, bool missing_is_default,
                                                  QString* error = nullptr);

/// QObject facade used by the app/settings: owns the current config, watches
/// the file for external edits (debounced), and reports warnings/errors.
class ConfigStore : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString path READ path NOTIFY pathChanged)
  Q_PROPERTY(QStringList warnings READ warningList NOTIFY configChanged)
  Q_PROPERTY(QStringList errors READ errorList NOTIFY configErrorsChanged)

 public:
  explicit ConfigStore(QObject* parent = nullptr);
  ~ConfigStore() override;

  /// Load from `path` (default when empty). Starts watching for changes.
  /// Returns false when the file exists but is invalid (errors() explains);
  /// the last good config (or defaults) remains active.
  bool loadFile(const QString& path = QString());
  /// Parse TOML text as if it were the file's contents (no disk access).
  bool loadText(const std::string& toml, const QString& fake_path = QString());
  /// Save `config` atomically to `path` and make it current.
  bool saveFile(const QString& path, const Config& config);
  bool save();  ///< save current config to path()
  bool reload();  ///< re-read path() from disk now

  const Config& config() const { return config_; }
  const std::vector<std::string>& warnings() const { return warnings_; }
  const std::vector<std::string>& errors() const { return errors_; }
  QStringList warningList() const;
  QStringList errorList() const;
  QString path() const { return path_; }

  /// Set one flat schema key, persist to path() (best effort) and apply.
  bool setKey(const std::string& key, const std::string& value, QString* error = nullptr);

  void setDebounceMs(int ms) { debounce_ms_ = ms; }
  void setWatchEnabled(bool enabled);

 signals:
  void configChanged();
  void configErrorsChanged();
  void pathChanged();

 private:
  void startWatching();
  void onFileChanged();
  bool applyParseResult(const ConfigParseResult& result, bool from_disk);

  Config config_;
  std::vector<std::string> warnings_;
  std::vector<std::string> errors_;
  QString path_;
  QFileSystemWatcher* watcher_ = nullptr;
  QTimer* debounce_ = nullptr;
  int debounce_ms_ = 120;
  bool watch_enabled_ = true;
};

}  // namespace prism::config

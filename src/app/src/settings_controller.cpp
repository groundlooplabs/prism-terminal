// SPDX-License-Identifier: MIT
#include "prism/app/settings_controller.hpp"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <map>
#include <set>
#include <string>

#include "prism/config/config.hpp"
#include "prism/pty/process.hpp"
#include "prism/theme/theme.hpp"

namespace prism::app {

namespace {

QString to_config_string(const QVariant& value) {
  switch (value.typeId()) {
    case QMetaType::Bool: return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    case QMetaType::Int:
    case QMetaType::LongLong:
    case QMetaType::UInt:
    case QMetaType::ULongLong: return QString::number(value.toLongLong());
    case QMetaType::Double:
    case QMetaType::Float: {
      const double d = value.toDouble();
      QString s = QString::number(d, 'g', 6);
      if (!s.contains('.') && !s.contains('e') && !s.contains('E')) s += QStringLiteral(".0");
      return s;
    }
    default: return value.toString();
  }
}

QVariantMap theme_map(const theme::Theme& t) {
  auto hex = [](const vtcore::Rgb& c) { return QString::fromStdString(theme::color_hex(c)); };
  QVariantMap m;
  m["name"] = QString::fromStdString(t.name);
  m["light"] = t.light;
  m["foreground"] = hex(t.fg);
  m["background"] = hex(t.bg);
  m["cursor"] = hex(t.cursor);
  m["selection"] = hex(t.selection_bg);
  m["selection_bg"] = hex(t.selection_bg);
  m["selection_fg"] = hex(t.selection_fg);
  m["accent"] = hex(t.ui_accent);
  m["muted"] = hex(t.ui_muted);
  m["border"] = hex(t.ui_border);
  m["error"] = hex(t.ui_error);
  m["warning"] = hex(t.ui_warning);
  m["success"] = hex(t.ui_success);
  QVariantList swatches;
  for (const auto& c : t.palette) swatches.push_back(hex(c));
  m["swatches"] = swatches;
  return m;
}

QString sanitize_theme_name(const QString& name) {
  QString out;
  for (QChar c : name) {
    if (c.isLetterOrNumber() || c == '-' || c == '_' || c == '.') out.append(c);
    else out.append('_');
  }
  if (out.isEmpty()) out = QStringLiteral("custom");
  return out;
}

}  // namespace

SettingsController::SettingsController(config::ConfigStore* store, QObject* parent)
    : QObject(parent), store_(store) {
  if (store_ != nullptr) {
    store_conn_ = connect(store_, &config::ConfigStore::configChanged, this, [this]() {
      ++revision_;
      emit revisionChanged();
    });
    connect(store_, &config::ConfigStore::configErrorsChanged, this, [this]() {
      ++revision_;
      emit revisionChanged();
    });
  }
}

QVariantMap SettingsController::values() const {
  QVariantMap out;
  if (store_ == nullptr) return out;
  for (const auto& entry : config::config_schema()) {
    const auto v = store_->config().get_flat(entry.key);
    out[QString::fromStdString(entry.key)] =
        v ? QString::fromStdString(*v) : QString::fromStdString(entry.default_value);
  }
  return out;
}

void SettingsController::setError(const QString& error) {
  last_error_ = error;
  emit lastErrorChanged();
}

void SettingsController::setInfo(const QString& info) {
  last_info_ = info;
  emit lastErrorChanged();
}

bool SettingsController::saveConfig(const config::Config& config) {
  if (store_ == nullptr) {
    setError(QStringLiteral("no config store"));
    return false;
  }
  if (!store_->saveFile(store_->path(), config)) {
    setError(QStringLiteral("failed to write config file"));
    return false;
  }
  setError(QString());
  return true;
}

// ---------------------------------------------------------------------------
// Schema values
// ---------------------------------------------------------------------------

QVariantList SettingsController::schema() const {
  QVariantList out;
  for (const auto& e : config::config_schema()) {
    QVariantMap m;
    m["key"] = QString::fromStdString(e.key);
    m["type"] = QString::fromStdString(e.type);
    m["category"] = QString::fromStdString(e.category);
    m["description"] = QString::fromStdString(e.description);
    m["default"] = QString::fromStdString(e.default_value);
    m["min"] = e.min;
    m["max"] = e.max;
    m["hasRange"] = e.has_range;
    QVariantList allowed;
    for (const auto& a : e.allowed) allowed.push_back(QString::fromStdString(a));
    m["allowed"] = allowed;
    out.push_back(m);
  }
  return out;
}

QVariant SettingsController::value(const QString& key) const {
  if (store_ == nullptr) return {};
  const auto v = store_->config().get_flat(key.toStdString());
  return v ? QString::fromStdString(*v) : QVariant();
}

bool SettingsController::setValue(const QString& key, const QVariant& value) {
  if (store_ == nullptr) return false;
  QString err;
  const QString str = to_config_string(value);
  if (!store_->setKey(key.toStdString(), str.toStdString(), &err)) {
    setError(err);
    return false;
  }
  setError(QString());
  setInfo(QString());
  return true;
}

// ---------------------------------------------------------------------------
// Themes, fonts, shells
// ---------------------------------------------------------------------------

QVariantList SettingsController::themes() const {
  std::vector<theme::Theme> all = theme::Theme::bundled();
  for (const auto& custom : theme::custom_themes()) {
    bool replaced = false;
    for (auto& existing : all) {
      if (existing.name == custom.name) {
        existing = custom;
        replaced = true;
        break;
      }
    }
    if (!replaced) all.push_back(custom);
  }
  QVariantList out;
  for (const auto& t : all) out.push_back(theme_map(t));
  return out;
}

QVariantList SettingsController::fontFamilies() const {
  QStringList families;
  families << QStringLiteral("monospace");
  if (qobject_cast<QGuiApplication*>(QCoreApplication::instance()) != nullptr) {
    const QStringList all = QFontDatabase::families();
    for (const QString& f : all) {
      if (QFontDatabase::isFixedPitch(f) && !families.contains(f)) families << f;
    }
  }
  std::sort(families.begin() + 1, families.end());
  QVariantList out;
  for (const QString& f : families) out.push_back(f);
  return out;
}

QVariantList SettingsController::shells() const {
  QVariantList out;
  out.push_back(QStringLiteral(""));  // auto-detect
  for (const auto& s : pty::available_shells()) out.push_back(QString::fromStdString(s));
  return out;
}

// ---------------------------------------------------------------------------
// Profiles
// ---------------------------------------------------------------------------

QVariantList SettingsController::profiles() const {
  QVariantList out;
  if (store_ == nullptr) return out;
  for (const auto& p : store_->config().profiles) {
    QVariantMap m;
    m["name"] = QString::fromStdString(p.name);
    m["shell"] = QString::fromStdString(p.shell);
    QStringList args;
    for (const auto& a : p.args) args << QString::fromStdString(a);
    m["args"] = args.join(' ');
    QStringList env;
    for (const auto& [k, v] : p.env) env << QString::fromStdString(k + "=" + v);
    m["env"] = env.join('\n');
    m["cwd"] = QString::fromStdString(p.cwd);
    m["login_shell"] = p.login_shell;
    m["theme"] = QString::fromStdString(p.theme);
    m["font_family"] = QString::fromStdString(p.font_family);
    m["font_size"] = p.font_size;
    out.push_back(m);
  }
  return out;
}

QStringList SettingsController::profileNames() const {
  QStringList out;
  if (store_ == nullptr) return out;
  for (const auto& p : store_->config().profiles) out << QString::fromStdString(p.name);
  return out;
}

namespace {

bool parse_profiles_list(const QVariantList& list, std::vector<config::ProfileConfig>& out,
                         QString& error) {
  out.clear();
  std::set<std::string> names;
  for (const QVariant& v : list) {
    const QVariantMap m = v.toMap();
    config::ProfileConfig p;
    p.name = m.value("name").toString().trimmed().toStdString();
    if (p.name.empty()) {
      error = QStringLiteral("profile name must not be empty");
      return false;
    }
    if (!names.insert(p.name).second) {
      error = QStringLiteral("duplicate profile name: ") + QString::fromStdString(p.name);
      return false;
    }
    p.shell = m.value("shell").toString().trimmed().toStdString();
    const QString args = m.value("args").toString().trimmed();
    if (!args.isEmpty()) {
      for (const QString& a :
           args.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts)) {
        p.args.push_back(a.toStdString());
      }
    }
    const QString env_text = m.value("env").toString();
    for (const QString& line : env_text.split('\n', Qt::SkipEmptyParts)) {
      const int eq = line.indexOf('=');
      if (eq <= 0) {
        error = QStringLiteral("invalid env line (expected KEY=VALUE): ") + line;
        return false;
      }
      p.env.emplace_back(line.left(eq).trimmed().toStdString(), line.mid(eq + 1).toStdString());
    }
    p.cwd = m.value("cwd").toString().trimmed().toStdString();
    p.login_shell = m.value("login_shell").toBool();
    p.theme = m.value("theme").toString().trimmed().toStdString();
    p.font_family = m.value("font_family").toString().trimmed().toStdString();
    bool ok = false;
    const double fs = m.value("font_size", "0").toDouble(&ok);
    if (!ok || fs < 0.0 || (fs > 0.0 && (fs < 6.0 || fs > 72.0))) {
      error = QStringLiteral("profile font_size must be 0 or between 6 and 72");
      return false;
    }
    p.font_size = fs;
    out.push_back(std::move(p));
  }
  if (out.empty()) {
    error = QStringLiteral("at least one profile is required");
    return false;
  }
  return true;
}

}  // namespace

bool SettingsController::updateProfile(int index, const QVariantMap& fields) {
  if (store_ == nullptr) return false;
  QVariantList list = profiles();
  if (index < 0 || index >= list.size()) {
    setError(QStringLiteral("invalid profile index"));
    return false;
  }
  QVariantMap merged = list[index].toMap();
  for (auto it = fields.begin(); it != fields.end(); ++it) merged[it.key()] = it.value();
  list[index] = merged;
  std::vector<config::ProfileConfig> parsed;
  QString error;
  if (!parse_profiles_list(list, parsed, error)) {
    setError(error);
    return false;
  }
  config::Config next = store_->config();
  next.profiles = std::move(parsed);
  // Validate through the TOML parser (covers default_profile + appearance).
  const auto validated = config::parse_config(next.to_toml());
  if (!validated.ok()) {
    setError(QString::fromStdString(validated.errors.front()));
    return false;
  }
  return saveConfig(validated.config);
}

bool SettingsController::addProfile(const QString& name) {
  if (store_ == nullptr) return false;
  QVariantList list = profiles();
  const QString trimmed = name.trimmed();
  if (trimmed.isEmpty()) {
    setError(QStringLiteral("profile name must not be empty"));
    return false;
  }
  for (const QVariant& v : list) {
    if (v.toMap().value("name").toString() == trimmed) {
      setError(QStringLiteral("profile already exists: ") + trimmed);
      return false;
    }
  }
  QVariantMap p;
  p["name"] = trimmed;
  p["shell"] = QStringLiteral("");
  p["args"] = QStringLiteral("");
  p["env"] = QStringLiteral("");
  p["cwd"] = QStringLiteral("");
  p["login_shell"] = false;
  p["theme"] = QStringLiteral("");
  p["font_family"] = QStringLiteral("");
  p["font_size"] = 0.0;
  list.push_back(p);
  std::vector<config::ProfileConfig> parsed;
  QString error;
  if (!parse_profiles_list(list, parsed, error)) {
    setError(error);
    return false;
  }
  config::Config next = store_->config();
  next.profiles = std::move(parsed);
  return saveConfig(next);
}

bool SettingsController::removeProfile(int index) {
  if (store_ == nullptr) return false;
  QVariantList list = profiles();
  if (index < 0 || index >= list.size() || list.size() <= 1) {
    setError(QStringLiteral("cannot remove the last profile"));
    return false;
  }
  const QString removed = list[index].toMap().value("name").toString();
  list.removeAt(index);
  std::vector<config::ProfileConfig> parsed;
  QString error;
  if (!parse_profiles_list(list, parsed, error)) {
    setError(error);
    return false;
  }
  config::Config next = store_->config();
  next.profiles = std::move(parsed);
  if (next.shell.default_profile == removed.toStdString()) {
    next.shell.default_profile = next.profiles.front().name;
  }
  const auto validated = config::parse_config(next.to_toml());
  if (!validated.ok()) {
    setError(QString::fromStdString(validated.errors.front()));
    return false;
  }
  return saveConfig(validated.config);
}

// ---------------------------------------------------------------------------
// Keybindings editor
// ---------------------------------------------------------------------------

QString SettingsController::defaultKeybinding(const QString& command_id) const {
  const config::Keybindings defaults = config::Keybindings::withDefaults();
  QStringList labels;
  for (const auto& b : defaults.bindings()) {
    if (b.command == command_id.toStdString()) {
      labels << QString::fromStdString(b.sequence.to_string());
    }
  }
  return labels.join(QStringLiteral(", "));
}

QVariantList SettingsController::keybindings() const {
  QVariantList out;
  if (store_ == nullptr) return out;
  const config::Config& cfg = store_->config();
  const config::Keybindings active = config::build_keybindings(cfg);
  std::set<std::string> commands_with_user_binding;
  for (const auto& [seq, cmd] : cfg.keybindings) {
    (void)seq;
    commands_with_user_binding.insert(cmd);
  }
  for (const auto& cmd : config::Keybindings::builtin_commands()) {
    QStringList labels;
    for (const auto& b : active.bindings()) {
      if (b.command == cmd.id) labels << QString::fromStdString(b.sequence.to_string());
    }
    QVariantMap m;
    m["id"] = QString::fromStdString(cmd.id);
    m["title"] = QString::fromStdString(cmd.title);
    m["category"] = QString::fromStdString(cmd.category);
    m["sequence"] = labels.join(QStringLiteral(", "));
    m["default"] = defaultKeybinding(QString::fromStdString(cmd.id));
    m["custom"] = commands_with_user_binding.count(cmd.id) > 0;
    out.push_back(m);
  }
  return out;
}

bool SettingsController::setKeybinding(const QString& command_id, const QString& sequence) {
  if (store_ == nullptr) return false;
  const std::string cmd = command_id.toStdString();
  bool known = false;
  for (const auto& c : config::Keybindings::builtin_commands()) {
    if (c.id == cmd) known = true;
  }
  if (!known) {
    setError(QStringLiteral("unknown command: ") + command_id);
    return false;
  }
  const QString trimmed = sequence.trimmed();
  config::Config next = store_->config();
  // Remove existing user entries for this command.
  for (auto it = next.keybindings.begin(); it != next.keybindings.end();) {
    if (it->second == cmd) it = next.keybindings.erase(it);
    else ++it;
  }
  if (trimmed.isEmpty()) {
    // Reset to defaults (only removes user overrides for this command).
    const auto validated = config::parse_config(next.to_toml());
    if (!validated.ok()) {
      setError(QString::fromStdString(validated.errors.front()));
      return false;
    }
    if (saveConfig(validated.config)) {
      setInfo(QStringLiteral("Reset to default"));
      return true;
    }
    return false;
  }
  const auto parsed = config::KeySequence::parse(trimmed.toStdString());
  if (!parsed) {
    setError(QStringLiteral("invalid key sequence: ") + trimmed);
    return false;
  }
  const std::string seq_text = parsed->to_string();
  // Conflict with another user-defined binding on the same sequence?
  const auto existing = next.keybindings.find(seq_text);
  if (existing != next.keybindings.end() && existing->second != cmd) {
    setError(QStringLiteral("'%1' is already bound to %2")
                 .arg(QString::fromStdString(seq_text), QString::fromStdString(existing->second)));
    return false;
  }
  // Reject conflicts between user bindings (prefix collisions etc.) via the
  // trie before persisting.
  next.keybindings[seq_text] = cmd;
  const auto validated = config::parse_config(next.to_toml());
  if (!validated.ok()) {
    setError(QString::fromStdString(validated.errors.front()));
    return false;
  }
  if (saveConfig(validated.config)) {
    setInfo(QStringLiteral("Shortcut updated"));
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Advanced raw TOML
// ---------------------------------------------------------------------------

QString SettingsController::rawToml() const {
  if (store_ == nullptr) return {};
  QFile f(store_->path());
  if (f.open(QIODevice::ReadOnly)) {
    return QString::fromUtf8(f.readAll());
  }
  return QString::fromStdString(store_->config().to_toml());
}

bool SettingsController::applyRawToml(const QString& toml) {
  if (store_ == nullptr) return false;
  const auto result = config::parse_config(toml.toStdString());
  if (!result.ok()) {
    QStringList errs;
    for (const auto& e : result.errors) errs << QString::fromStdString(e);
    setError(errs.join(QStringLiteral("\n")));
    return false;
  }
  QString err;
  if (!config::save_config_file(store_->path(), result.config, &err)) {
    setError(err);
    return false;
  }
  if (!store_->reload()) {
    QStringList errs;
    for (const auto& e : store_->errors()) errs << QString::fromStdString(e);
    setError(errs.join(QStringLiteral("\n")));
    return false;
  }
  setError(QString());
  setInfo(result.warnings.empty()
              ? QStringLiteral("Configuration applied")
              : QStringLiteral("Applied with %1 warning(s)").arg(result.warnings.size()));
  return true;
}

bool SettingsController::reloadFromDisk() {
  if (store_ == nullptr) return false;
  if (!store_->reload()) {
    QStringList errs;
    for (const auto& e : store_->errors()) errs << QString::fromStdString(e);
    setError(errs.join(QStringLiteral("\n")));
    return false;
  }
  setError(QString());
  setInfo(QStringLiteral("Reloaded from disk"));
  return true;
}

// ---------------------------------------------------------------------------
// Theme editor (T5.5)
// ---------------------------------------------------------------------------

QVariantMap SettingsController::themeFields(const QString& name) const {
  const auto found = theme::find_theme(name.toStdString());
  return theme_map(found ? *found : theme::Theme::default_dark());
}

bool SettingsController::themeFromFields(const QVariantMap& fields, theme::Theme* out) {
  const QString base_name = fields.value("name").toString();
  theme::Theme t =
      theme::find_theme(base_name.toStdString()).value_or(theme::Theme::default_dark());
  t.name = base_name.trimmed().toStdString();
  if (t.name.empty()) t.name = "custom";
  auto parse = [this](const QVariant& v, vtcore::Rgb& target) -> bool {
    const auto parsed = theme::parse_color(v.toString().toStdString());
    if (!parsed) {
      setError(QStringLiteral("invalid color: ") + v.toString());
      return false;
    }
    target = *parsed;
    return true;
  };
  if (!parse(fields.value("foreground"), t.fg)) return false;
  if (!parse(fields.value("background"), t.bg)) return false;
  if (!parse(fields.value("cursor"), t.cursor)) return false;
  if (!parse(fields.value("selection_fg", QString::fromStdString(theme::color_hex(t.selection_fg))),
             t.selection_fg)) {
    return false;
  }
  if (!parse(fields.value("selection_bg",
                          fields.value("selection",
                                       QString::fromStdString(theme::color_hex(t.selection_bg)))),
             t.selection_bg)) {
    return false;
  }
  const QVariantList swatches = fields.value("swatches").toList();
  for (int i = 0; i < 16 && i < swatches.size(); ++i) {
    if (!parse(swatches[i], t.palette[static_cast<std::size_t>(i)])) return false;
  }
  if (fields.contains("light")) {
    if (fields.value("light").typeId() == QMetaType::Bool) t.light = fields.value("light").toBool();
  } else {
    t.light = theme::relative_luminance(t.bg) > theme::relative_luminance(t.fg);
  }
  // Derive UI tokens from the terminal palette.
  auto blend = [](vtcore::Rgb a, vtcore::Rgb b, double k) {
    auto mix = [k](std::uint8_t x, std::uint8_t y) {
      return static_cast<std::uint8_t>(static_cast<double>(x) * k +
                                       static_cast<double>(y) * (1.0 - k) + 0.5);
    };
    return vtcore::Rgb{mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b)};
  };
  t.ui_bg = t.bg;
  t.ui_fg = t.fg;
  t.ui_muted = blend(t.fg, t.bg, 0.52);
  t.ui_border = blend(t.fg, t.bg, 0.80);
  t.ui_accent = t.palette[4];
  t.ui_error = t.palette[1];
  t.ui_warning = t.palette[3];
  t.ui_success = t.palette[2];
  t.shell_overrides.clear();
  *out = std::move(t);
  return true;
}

QString SettingsController::themeToToml(const QVariantMap& fields) {
  theme::Theme t;
  if (!themeFromFields(fields, &t)) return {};
  setError(QString());
  return QString::fromStdString(t.to_toml());
}

bool SettingsController::saveTheme(const QVariantMap& fields) {
  theme::Theme t;
  if (!themeFromFields(fields, &t)) return false;
  const QString file_name = sanitize_theme_name(QString::fromStdString(t.name)) + ".toml";
  const QString dir = QString::fromStdString(theme::custom_themes_dir());
  if (!QDir().mkpath(dir)) {
    setError(QStringLiteral("cannot create themes directory"));
    return false;
  }
  const QString path = dir + "/" + file_name;
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    setError(file.errorString());
    return false;
  }
  const std::string toml = t.to_toml();
  file.write(toml.data(), static_cast<qint64>(toml.size()));
  if (!file.commit()) {
    setError(file.errorString());
    return false;
  }
  setError(QString());
  setInfo(QStringLiteral("Theme saved: ") + file_name);
  ++revision_;
  emit revisionChanged();
  return true;
}

}  // namespace prism::app

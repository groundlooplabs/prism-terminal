// SPDX-License-Identifier: MIT
#include "prism/app/omarchy.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QProcess>
#include <QTimer>

#include <algorithm>

namespace prism::app {

namespace {

QString env_string(const char* name) {
  return QString::fromLocal8Bit(qgetenv(name)).trimmed();
}

QString home_dir() {
  const QString home = env_string("HOME");
  return home.isEmpty() ? QDir::homePath() : home;
}

QString config_home() {
  const QString xdg = env_string("XDG_CONFIG_HOME");
  return xdg.isEmpty() ? home_dir() + QStringLiteral("/.config") : xdg;
}

QString state_home() {
  const QString xdg = env_string("XDG_STATE_HOME");
  return xdg.isEmpty() ? home_dir() + QStringLiteral("/.local/state") : xdg;
}

bool file_exists(const QString& path) {
  return !path.isEmpty() && QFileInfo::exists(path) && QFileInfo(path).isFile();
}

}  // namespace

OmarchyIntegration::OmarchyIntegration(QObject* parent) : QObject(parent) {
  watcher_ = new QFileSystemWatcher(this);
  debounce_ = new QTimer(this);
  debounce_->setSingleShot(true);
  debounce_->setInterval(120);
  connect(debounce_, &QTimer::timeout, this, [this]() { (void)reload(); });
  connect(watcher_, &QFileSystemWatcher::fileChanged, this, [this]() { scheduleReload(); });
  connect(watcher_, &QFileSystemWatcher::directoryChanged, this, [this]() { scheduleReload(); });
  font_query_ = []() { return queryMonospaceFont(); };
  theme_file_ = locateThemeFile();
}

QString OmarchyIntegration::locateThemeFile() {
  const QString override_path = env_string("PRISM_OMARCHY_THEME");
  if (!override_path.isEmpty()) return override_path;
  const QStringList candidates = {
      state_home() + QStringLiteral("/omarchy/current/theme/colors.toml"),
      home_dir() + QStringLiteral("/.local/state/omarchy/current/theme/colors.toml"),
      config_home() + QStringLiteral("/omarchy/current/theme/colors.toml"),
      home_dir() + QStringLiteral("/.config/omarchy/current/theme/colors.toml"),
  };
  for (const QString& candidate : candidates) {
    if (file_exists(candidate)) return candidate;
  }
  return {};
}

bool OmarchyIntegration::envEnabled() {
  const QString v = env_string("PRISM_OMARCHY").toLower();
  return v == QLatin1String("1") || v == QLatin1String("true") || v == QLatin1String("yes") ||
         v == QLatin1String("on");
}

QString OmarchyIntegration::queryMonospaceFont() {
  QProcess proc;
  proc.start(QStringLiteral("fc-match"),
             {QStringLiteral("monospace"), QStringLiteral("-f"), QStringLiteral("%{family}\n")});
  if (!proc.waitForStarted(500)) return {};
  if (!proc.waitForFinished(1000)) {
    proc.kill();
    proc.waitForFinished(200);
    return {};
  }
  if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) return {};
  const QString out = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
  if (out.isEmpty()) return {};
  const QString first_line = out.section(QLatin1Char('\n'), 0, 0).trimmed();
  const QString first_family = first_line.section(QLatin1Char(','), 0, 0).trimmed();
  return first_family;
}

void OmarchyIntegration::setFontQueryForTest(std::function<QString()> query) {
  font_query_ = query ? std::move(query) : std::function<QString()>([this]() {
    return queryMonospaceFont();
  });
}

void OmarchyIntegration::setThemeFile(const QString& path) {
  if (theme_file_ == path) return;
  theme_file_ = path;
  emit themeFileChanged();
  if (enabled_) {
    (void)reload();
    setupWatchers();
  }
}

void OmarchyIntegration::setEnabled(bool enabled) {
  if (enabled_ == enabled) return;
  enabled_ = enabled;
  emit enabledChanged();
  if (!enabled_) {
    debounce_->stop();
    const QStringList files = watcher_->files();
    if (!files.isEmpty()) watcher_->removePaths(files);
    const QStringList dirs = watcher_->directories();
    if (!dirs.isEmpty()) watcher_->removePaths(dirs);
    theme_.reset();
    font_family_.clear();
    return;
  }
  if (theme_file_.isEmpty()) theme_file_ = locateThemeFile();
  (void)reload();
  setupWatchers();
}

bool OmarchyIntegration::reload() {
  if (!enabled_ || theme_file_.isEmpty()) return false;
  QFile file(theme_file_);
  if (!file.open(QIODevice::ReadOnly)) return false;
  const QByteArray data = file.readAll();
  const auto parsed = theme::import::omarchy(
      std::string_view(data.constData(), static_cast<std::size_t>(data.size())));
  if (!parsed.has_value()) return false;

  const bool theme_dirty = !theme_.has_value() || theme_->to_toml() != parsed->to_toml();
  if (theme_dirty) {
    theme_ = *parsed;
    emit themeChanged();
  }
  const QString family = font_query_ ? font_query_().trimmed() : QString();
  if (family != font_family_) {
    font_family_ = family;
    emit fontFamilyChanged();
  }
  setupWatchers();
  return true;
}

void OmarchyIntegration::scheduleReload() {
  if (!enabled_) return;
  debounce_->start();
}

void OmarchyIntegration::setupWatchers() {
  const QStringList files = watcher_->files();
  if (!files.isEmpty()) watcher_->removePaths(files);
  const QStringList dirs = watcher_->directories();
  if (!dirs.isEmpty()) watcher_->removePaths(dirs);
  if (!enabled_ || theme_file_.isEmpty()) return;

  const QFileInfo info(theme_file_);
  if (info.exists()) watcher_->addPath(theme_file_);
  const QString theme_dir = info.absolutePath();
  if (QFileInfo::exists(theme_dir)) watcher_->addPath(theme_dir);
  // Omarchy swaps `current` and theme directories; watch the parent too.
  const QString parent_dir = QFileInfo(theme_dir).absolutePath();
  if (!parent_dir.isEmpty() && QFileInfo::exists(parent_dir)) watcher_->addPath(parent_dir);
  // Font changes rewrite fontconfig configuration / aliases.
  const QString fc_dir = config_home() + QStringLiteral("/fontconfig");
  if (QFileInfo::exists(fc_dir)) watcher_->addPath(fc_dir);
}

}  // namespace prism::app

// SPDX-License-Identifier: MIT
// Prism app — settings GUI backend (PLAN.md T5.4/T5.5).
// Exposes schema values, theme gallery/editor data, profiles and keybinding
// editing over ConfigStore; every change is validated and persisted to
// prism.toml (no hidden state).
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include "prism/config/config.hpp"
#include "prism/theme/theme.hpp"

namespace prism::app {

class SettingsController : public QObject {
  Q_OBJECT
  Q_PROPERTY(prism::config::ConfigStore* store READ store CONSTANT)
  Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
  Q_PROPERTY(QVariantMap values READ values NOTIFY revisionChanged)
  Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
  Q_PROPERTY(QString lastInfo READ lastInfo NOTIFY lastErrorChanged)

 public:
  explicit SettingsController(config::ConfigStore* store, QObject* parent = nullptr);

  config::ConfigStore* store() const { return store_; }
  int revision() const { return revision_; }
  QVariantMap values() const;
  QString lastError() const { return last_error_; }
  QString lastInfo() const { return last_info_; }

  // Schema-driven scalar settings.
  Q_INVOKABLE QVariantList schema() const;
  Q_INVOKABLE QVariant value(const QString& key) const;
  Q_INVOKABLE bool setValue(const QString& key, const QVariant& value);

  // Appearance / themes.
  Q_INVOKABLE QVariantList themes() const;
  Q_INVOKABLE QVariantList fontFamilies() const;
  Q_INVOKABLE QVariantList shells() const;

  // Shell profiles.
  Q_INVOKABLE QVariantList profiles() const;
  Q_INVOKABLE QStringList profileNames() const;
  Q_INVOKABLE bool updateProfile(int index, const QVariantMap& fields);
  Q_INVOKABLE bool addProfile(const QString& name);
  Q_INVOKABLE bool removeProfile(int index);

  // Keybindings editor (conflict detection via the keybinding trie).
  Q_INVOKABLE QVariantList keybindings() const;
  Q_INVOKABLE bool setKeybinding(const QString& command_id, const QString& sequence);
  Q_INVOKABLE QString defaultKeybinding(const QString& command_id) const;

  // Advanced raw TOML editor.
  Q_INVOKABLE QString rawToml() const;
  Q_INVOKABLE bool applyRawToml(const QString& toml);
  Q_INVOKABLE bool reloadFromDisk();

  // Theme editor (T5.5).
  Q_INVOKABLE QVariantMap themeFields(const QString& name) const;
  Q_INVOKABLE QString themeToToml(const QVariantMap& fields);
  Q_INVOKABLE bool saveTheme(const QVariantMap& fields);

 signals:
  void revisionChanged();
  void lastErrorChanged();

 private:
  bool saveConfig(const config::Config& config);
  void setError(const QString& error);
  void setInfo(const QString& info);
  bool themeFromFields(const QVariantMap& fields, theme::Theme* out);

  config::ConfigStore* store_ = nullptr;
  int revision_ = 0;
  QString last_error_;
  QString last_info_;
  QMetaObject::Connection store_conn_;
};

}  // namespace prism::app

// SPDX-License-Identifier: MIT
// Prism app — central motion system (PLAN.md T6.1).
//
// One Motion singleton (also exposed to QML as `Prism.Motion`) owns every
// animation duration, easing curve and spring token, a global speed multiplier
// and reduce-motion handling. Reduce-motion is enabled by config
// (`appearance.reduce_motion`), the system/desktop preference, or environment
// overrides; when active every transition duration collapses to 0 ms and
// progress helpers report completion immediately.
#pragma once

#include <QByteArray>
#include <QColor>
#include <QEasingCurve>
#include <QObject>
#include <QString>
#include <QVariantMap>

#include <cstdint>
#include <functional>

namespace prism::app {

class Motion : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool reduceMotion READ reduceMotion NOTIFY reduceMotionChanged)
  Q_PROPERTY(bool configReduceMotion READ configReduceMotion WRITE setConfigReduceMotion NOTIFY
                 reduceMotionChanged)
  Q_PROPERTY(bool systemReduceMotion READ systemReduceMotion NOTIFY reduceMotionChanged)
  Q_PROPERTY(qreal speed READ speed WRITE setSpeed NOTIFY speedChanged)
  /// Incremented whenever speed or reduce-motion settings change; QML
  /// duration bindings read this so they re-evaluate reactively.
  Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

 public:
  struct SpringToken {
    const char* name;
    double stiffness;  // spring constant k (N/m-ish)
    double damping;    // damping coefficient c
    double mass;       // mass m
  };

  explicit Motion(QObject* parent = nullptr);

  /// Process-wide singleton; registered as the QML `Prism.Motion` singleton.
  static Motion& instance();

  // ------------------------------------------------------------- properties
  bool reduceMotion() const { return config_reduce_ || system_reduce_; }
  bool configReduceMotion() const { return config_reduce_; }
  void setConfigReduceMotion(bool reduce);
  bool systemReduceMotion() const { return system_reduce_; }
  qreal speed() const { return speed_; }
  int revision() const { return revision_; }
  /// Global speed multiplier: > 1 is faster (shorter durations), 0.1..5.0.
  void setSpeed(qreal speed);

  /// Re-read environment / GTK / KDE desktop settings.
  Q_INVOKABLE void refreshSystemReduceMotion();
  /// Pure detection helper (also callable from tests).
  static bool detectSystemReduceMotion();
  static bool envReduceMotion();

  // ---------------------------------------------------------------- tokens
  Q_INVOKABLE int baseDuration(const QString& token) const;
  /// Effective duration in milliseconds: base / speed, 0 when reduce motion.
  Q_INVOKABLE int duration(const QString& token = QStringLiteral("normal")) const;
  Q_INVOKABLE int easingType(const QString& token = QStringLiteral("standard")) const;
  Q_INVOKABLE QEasingCurve easing(const QString& token = QStringLiteral("standard")) const;
  /// Spring parameters: { stiffness, damping, mass } for a named token.
  Q_INVOKABLE QVariantMap spring(const QString& token = QStringLiteral("gentle")) const;
  /// Analytic damped-spring value at `elapsed_ms` (seconds internally),
  /// moving from `from` to `to`; may overshoot 1.0 before settling.
  Q_INVOKABLE double springValue(const QString& token, double elapsed_ms, double from = 0.0,
                                 double to = 1.0) const;
  /// Spring value evaluated at the current (injectable) clock relative to
  /// `start_ms`.
  Q_INVOKABLE double springProgress(const QString& token, qint64 start_ms, double from = 0.0,
                                    double to = 1.0) const;

  // ------------------------------------------------------------- clock / progress
  /// Monotonic milliseconds; injectable for deterministic tests.
  Q_INVOKABLE qint64 now() const;
  Q_INVOKABLE double progress(const QString& token, qint64 start_ms) const;
  Q_INVOKABLE bool finished(const QString& token, qint64 start_ms) const;

  /// Test hook: deterministic clock returning monotonic milliseconds.
  void setClockForTest(std::function<qint64()> clock);
  void resetClockForTest();
  /// Test hook: force the system-reduce-motion flag without touching files.
  void setSystemReduceMotionForTest(bool reduce);

 signals:
  void reduceMotionChanged();
  void speedChanged();
  void revisionChanged();

 private:
  bool config_reduce_ = false;
  bool system_reduce_ = false;
  qreal speed_ = 1.0;
  int revision_ = 0;
  std::function<qint64()> clock_;
};

/// Register `Prism.Motion` as a QML singleton (call before creating views).
void registerMotionQmlType();

QColor animatedColor(const QColor& from, const QColor& to, double t);
double smoothStep(double t);

}  // namespace prism::app

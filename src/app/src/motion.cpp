// SPDX-License-Identifier: MIT
#include "prism/app/motion.hpp"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QTextStream>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>

namespace prism::app {

namespace {

struct DurationDef {
  const char* name;
  int ms;
};
constexpr std::array<DurationDef, 6> kDurations = {{
    {"instant", 0},
    {"flash", 90},
    {"fast", 120},
    {"normal", 180},
    {"page", 200},
    {"slow", 280},
}};

struct EasingDef {
  const char* name;
  QEasingCurve::Type type;
};
constexpr std::array<EasingDef, 6> kEasings = {{
    {"linear", QEasingCurve::Linear},
    {"standard", QEasingCurve::OutCubic},
    {"enter", QEasingCurve::OutCubic},
    {"exit", QEasingCurve::InCubic},
    {"emphasized", QEasingCurve::OutQuint},
    {"bounce", QEasingCurve::OutBack},
}};

constexpr std::array<Motion::SpringToken, 4> kSprings = {{
    {"gentle", 170.0, 22.0, 1.0},
    {"snappy", 300.0, 28.0, 1.0},
    {"bouncy", 320.0, 16.0, 1.0},
    {"stiff", 420.0, 34.0, 1.0},
}};

QString truthyEnvValue(const char* name, bool* found) {
  const QByteArray v = qgetenv(name);
  if (v.isEmpty()) {
    *found = false;
    return {};
  }
  *found = true;
  return QString::fromLatin1(v).trimmed().toLower();
}

bool isFalseLike(const QString& v) {
  return v == QLatin1String("0") || v == QLatin1String("false") ||
         v == QLatin1String("off") || v == QLatin1String("no");
}

bool iniKeyIsFalse(const QString& path, const QString& key) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
  QTextStream in(&file);
  while (!in.atEnd()) {
    const QString line = in.readLine().trimmed();
    if (line.startsWith('#') || line.startsWith(';')) continue;
    const int eq = line.indexOf('=');
    if (eq <= 0) continue;
    if (line.left(eq).trimmed() == key) {
      return isFalseLike(line.mid(eq + 1).trimmed().toLower());
    }
  }
  return false;
}

bool iniKeyIsZero(const QString& path, const QString& key) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
  QTextStream in(&file);
  while (!in.atEnd()) {
    const QString line = in.readLine().trimmed();
    if (line.startsWith('#') || line.startsWith(';')) continue;
    const int eq = line.indexOf('=');
    if (eq <= 0) continue;
    if (line.left(eq).trimmed() == key) {
      bool ok = false;
      const double v = line.mid(eq + 1).trimmed().toDouble(&ok);
      return ok && v == 0.0;
    }
  }
  return false;
}

QString configHome() {
  const QString xdg = QString::fromLocal8Bit(qgetenv("XDG_CONFIG_HOME"));
  if (!xdg.isEmpty()) return xdg;
  return QDir::homePath() + QStringLiteral("/.config");
}

}  // namespace

Motion::Motion(QObject* parent) : QObject(parent) {
  system_reduce_ = detectSystemReduceMotion();
}

Motion& Motion::instance() {
  static Motion motion;
  return motion;
}

bool Motion::envReduceMotion() {
  bool found = false;
  const QString v = truthyEnvValue("PRISM_REDUCE_MOTION", &found);
  if (found) return !isFalseLike(v);
  const QString no_anim = truthyEnvValue("NO_ANIMATIONS", &found);
  if (found) return !isFalseLike(no_anim);
  return false;
}

bool Motion::detectSystemReduceMotion() {
  if (envReduceMotion()) return true;
  const QString cfg = configHome();
  // GTK/GNOME animation toggle.
  if (iniKeyIsFalse(cfg + QStringLiteral("/gtk-3.0/settings.ini"),
                    QStringLiteral("gtk-enable-animations"))) {
    return true;
  }
  if (iniKeyIsFalse(cfg + QStringLiteral("/gtk-4.0/settings.ini"),
                    QStringLiteral("gtk-enable-animations"))) {
    return true;
  }
  // KDE global animation duration factor (0 disables animations).
  if (iniKeyIsZero(cfg + QStringLiteral("/kdeglobals"),
                   QStringLiteral("AnimationDurationFactor"))) {
    return true;
  }
  return false;
}

void Motion::refreshSystemReduceMotion() {
  const bool next = detectSystemReduceMotion();
  if (next == system_reduce_) return;
  system_reduce_ = next;
  ++revision_;
  emit reduceMotionChanged();
  emit revisionChanged();
}

void Motion::setConfigReduceMotion(bool reduce) {
  if (config_reduce_ == reduce) return;
  config_reduce_ = reduce;
  ++revision_;
  emit reduceMotionChanged();
  emit revisionChanged();
}

void Motion::setSystemReduceMotionForTest(bool reduce) {
  if (system_reduce_ == reduce) return;
  system_reduce_ = reduce;
  ++revision_;
  emit reduceMotionChanged();
  emit revisionChanged();
}

void Motion::setSpeed(qreal speed) {
  const qreal next = std::clamp<qreal>(speed, 0.1, 5.0);
  if (qFuzzyCompare(speed_, next)) return;
  speed_ = next;
  ++revision_;
  emit speedChanged();
  emit revisionChanged();
}

int Motion::baseDuration(const QString& token) const {
  const std::string t = token.toStdString();
  for (const auto& d : kDurations) {
    if (t == d.name) return d.ms;
  }
  return 180;  // unknown tokens fall back to "normal"
}

int Motion::duration(const QString& token) const {
  if (reduceMotion()) return 0;
  const int base = baseDuration(token);
  if (base <= 0) return 0;
  return std::max(0, static_cast<int>(std::lround(static_cast<double>(base) / speed_)));
}

int Motion::easingType(const QString& token) const {
  const std::string t = token.toStdString();
  for (const auto& e : kEasings) {
    if (t == e.name) return static_cast<int>(e.type);
  }
  return static_cast<int>(QEasingCurve::OutCubic);
}

QEasingCurve Motion::easing(const QString& token) const {
  return QEasingCurve(static_cast<QEasingCurve::Type>(easingType(token)));
}

QVariantMap Motion::spring(const QString& token) const {
  const std::string t = token.toStdString();
  const SpringToken* s = &kSprings[0];
  for (const auto& cand : kSprings) {
    if (t == cand.name) {
      s = &cand;
      break;
    }
  }
  QVariantMap out;
  out[QStringLiteral("name")] = QString::fromLatin1(s->name);
  out[QStringLiteral("stiffness")] = s->stiffness;
  out[QStringLiteral("damping")] = s->damping;
  out[QStringLiteral("mass")] = s->mass;
  return out;
}

double Motion::springValue(const QString& token, double elapsed_ms, double from,
                           double to) const {
  const QVariantMap params = spring(token);
  const double k = params.value(QStringLiteral("stiffness")).toDouble();
  const double c = params.value(QStringLiteral("damping")).toDouble();
  const double m = std::max(1e-6, params.value(QStringLiteral("mass")).toDouble());
  const double t = std::max(0.0, elapsed_ms) / 1000.0;
  if (t == 0.0) return from;
  // Solve the damped harmonic oscillator starting at x=0 with v=0, driven
  // toward x=1 by the spring: m x'' + c x' + k x = k.
  const double disc = c * c - 4.0 * m * k;
  double x = 1.0;
  if (disc > 1e-9) {
    const double sq = std::sqrt(disc);
    const double r1 = (-c + sq) / (2.0 * m);
    const double r2 = (-c - sq) / (2.0 * m);
    // y = x - 1, y(0) = -1, y'(0) = 0.
    const double e1 = std::exp(r1 * t);
    const double e2 = std::exp(r2 * t);
    const double y = (r2 * e1 - r1 * e2) / (r1 - r2);
    x = 1.0 + y;
  } else if (disc < -1e-9) {
    const double omega0 = std::sqrt(k / m);
    const double zeta = c / (2.0 * std::sqrt(k * m));
    const double omega_d = omega0 * std::sqrt(std::max(0.0, 1.0 - zeta * zeta));
    const double decay = std::exp(-zeta * omega0 * t);
    if (omega_d < 1e-9) {
      x = 1.0 - decay * (1.0 + omega0 * t);
    } else {
      x = 1.0 - decay * (std::cos(omega_d * t) +
                         (zeta * omega0 / omega_d) * std::sin(omega_d * t));
    }
  } else {
    const double omega0 = std::sqrt(k / m);
    const double decay = std::exp(-omega0 * t);
    x = 1.0 - decay * (1.0 + omega0 * t);
  }
  return from + (to - from) * x;
}

double Motion::springProgress(const QString& token, qint64 start_ms, double from,
                              double to) const {
  const double elapsed = static_cast<double>(now() - start_ms);
  return springValue(token, elapsed, from, to);
}

qint64 Motion::now() const {
  if (clock_) return clock_();
  static const auto origin = std::chrono::steady_clock::now();
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now() - origin)
      .count();
}

double Motion::progress(const QString& token, qint64 start_ms) const {
  if (reduceMotion()) return 1.0;
  const int total = duration(token);
  if (total <= 0) return 1.0;
  const double elapsed = static_cast<double>(now() - start_ms);
  return std::clamp(elapsed / static_cast<double>(total), 0.0, 1.0);
}

bool Motion::finished(const QString& token, qint64 start_ms) const {
  if (reduceMotion()) return true;
  if (duration(token) <= 0) return true;
  return now() - start_ms >= duration(token);
}

void Motion::setClockForTest(std::function<qint64()> clock) { clock_ = std::move(clock); }
void Motion::resetClockForTest() { clock_ = nullptr; }

QColor animatedColor(const QColor& from, const QColor& to, double t) {
  const double k = std::clamp(t, 0.0, 1.0);
  auto mix = [k](int a, int b) {
    return static_cast<int>(std::lround(static_cast<double>(a) +
                                        (static_cast<double>(b) - a) * k));
  };
  return QColor(mix(from.red(), to.red()), mix(from.green(), to.green()),
                mix(from.blue(), to.blue()), mix(from.alpha(), to.alpha()));
}

double smoothStep(double t) {
  const double k = std::clamp(t, 0.0, 1.0);
  return k * k * (3.0 - 2.0 * k);
}

void registerMotionQmlType() {
  static bool registered = false;
  if (registered) return;
  registered = true;
  qmlRegisterSingletonType<Motion>("Prism", 1, 0, "Motion",
                                   [](QQmlEngine*, QJSEngine*) -> QObject* {
                                     Motion* motion = &Motion::instance();
                                     QQmlEngine::setObjectOwnership(motion,
                                                                    QQmlEngine::CppOwnership);
                                     return motion;
                                   });
}

}  // namespace prism::app

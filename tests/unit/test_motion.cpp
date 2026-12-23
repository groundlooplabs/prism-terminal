// SPDX-License-Identifier: MIT
// Motion system unit tests (T6.1): tokens, speed, reduce-motion sources,
// easing, springs and injected-clock progress/finish.
#include <catch2/catch.hpp>

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTemporaryDir>

#include "prism/app/motion.hpp"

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

void write_file(const QString& path, const QByteArray& content) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  REQUIRE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
  f.write(content);
}

}  // namespace

TEST_CASE("Motion: duration tokens scale with speed and clamp", "[motion]") {
  Motion m;
  REQUIRE(m.speed() == Approx(1.0));
  REQUIRE(m.baseDuration("instant") == 0);
  REQUIRE(m.baseDuration("fast") == 120);
  REQUIRE(m.baseDuration("normal") == 180);
  REQUIRE(m.baseDuration("page") == 200);
  REQUIRE(m.baseDuration("slow") == 280);
  REQUIRE(m.baseDuration("does-not-exist") == 180);
  REQUIRE(m.duration("instant") == 0);
  REQUIRE(m.duration("fast") == 120);
  REQUIRE(m.duration("unknown-token") == 180);

  int speed_changes = 0;
  QObject::connect(&m, &Motion::speedChanged, [&] { ++speed_changes; });
  m.setSpeed(2.0);
  REQUIRE(speed_changes == 1);
  REQUIRE(m.duration("fast") == 60);
  REQUIRE(m.duration("normal") == 90);
  m.setSpeed(0.5);
  REQUIRE(speed_changes == 2);
  REQUIRE(m.duration("fast") == 240);
  m.setSpeed(100.0);
  REQUIRE(m.speed() == Approx(5.0));
  REQUIRE(m.duration("fast") == 24);
  m.setSpeed(0.0);
  REQUIRE(m.speed() == Approx(0.1));
  REQUIRE(m.duration("fast") == 1200);
  m.setSpeed(1.0);
  REQUIRE(speed_changes == 5);
}

TEST_CASE("Motion: reduce motion disables transitions and completes progress", "[motion]") {
  Motion m;
  REQUIRE_FALSE(m.reduceMotion());
  int changes = 0;
  QObject::connect(&m, &Motion::reduceMotionChanged, [&] { ++changes; });

  qint64 fake_now = 1000;
  m.setClockForTest([&] { return fake_now; });
  const qint64 start = 1000;
  REQUIRE_FALSE(m.finished("fast", start));
  fake_now = 1060;
  REQUIRE(m.progress("fast", start) == Approx(0.5));
  REQUIRE_FALSE(m.finished("fast", start));

  m.setConfigReduceMotion(true);
  REQUIRE(m.reduceMotion());
  REQUIRE(changes == 1);
  REQUIRE(m.duration("fast") == 0);
  REQUIRE(m.duration("slow") == 0);
  REQUIRE(m.progress("fast", start) == Approx(1.0));
  REQUIRE(m.finished("fast", start));
  m.setConfigReduceMotion(true);
  REQUIRE(changes == 1);

  // System reduce-motion also contributes even when config is off.
  m.setConfigReduceMotion(false);
  REQUIRE(changes == 2);
  m.setSystemReduceMotionForTest(true);
  REQUIRE(m.systemReduceMotion());
  REQUIRE(m.reduceMotion());
  REQUIRE(m.duration("normal") == 0);
  REQUIRE(changes == 3);
  m.setSystemReduceMotionForTest(false);
  REQUIRE_FALSE(m.reduceMotion());
  REQUIRE(m.duration("normal") == 180);
  REQUIRE(changes == 4);
}

TEST_CASE("Motion: system reduce-motion detection from env and desktop config", "[motion]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  EnvGuard xdg("XDG_CONFIG_HOME", tmp.path().toUtf8());
  EnvGuard pr("PRISM_REDUCE_MOTION", QByteArray());
  EnvGuard noanim("NO_ANIMATIONS", QByteArray());

  REQUIRE_FALSE(Motion::detectSystemReduceMotion());

  // Environment override.
  {
    EnvGuard pr_on("PRISM_REDUCE_MOTION", "1");
    REQUIRE(Motion::detectSystemReduceMotion());
    REQUIRE(Motion::envReduceMotion());
  }
  {
    EnvGuard pr_off("PRISM_REDUCE_MOTION", "0");
    REQUIRE_FALSE(Motion::detectSystemReduceMotion());
  }
  {
    EnvGuard no_anim("NO_ANIMATIONS", "true");
    REQUIRE(Motion::detectSystemReduceMotion());
  }

  // GTK settings.ini gtk-enable-animations=false.
  const QString gtk3 = tmp.path() + "/gtk-3.0/settings.ini";
  write_file(gtk3, "[Settings]\ngtk-enable-animations=false\n");
  REQUIRE(Motion::detectSystemReduceMotion());
  write_file(gtk3, "[Settings]\ngtk-enable-animations=true\n");
  REQUIRE_FALSE(Motion::detectSystemReduceMotion());

  // KDE kdeglobals AnimationDurationFactor=0.
  write_file(tmp.path() + "/kdeglobals", "[KDE]\nAnimationDurationFactor=0\n");
  REQUIRE(Motion::detectSystemReduceMotion());
  write_file(tmp.path() + "/kdeglobals", "[KDE]\nAnimationDurationFactor=1.0\n");
  REQUIRE_FALSE(Motion::detectSystemReduceMotion());

  // refreshSystemReduceMotion updates and notifies.
  Motion m;
  REQUIRE_FALSE(m.systemReduceMotion());
  int changes = 0;
  QObject::connect(&m, &Motion::reduceMotionChanged, [&] { ++changes; });
  {
    EnvGuard pr_on("PRISM_REDUCE_MOTION", "1");
    m.refreshSystemReduceMotion();
    REQUIRE(m.systemReduceMotion());
    REQUIRE(m.reduceMotion());
    REQUIRE(changes == 1);
    m.refreshSystemReduceMotion();
    REQUIRE(changes == 1);
  }
  m.refreshSystemReduceMotion();
  REQUIRE_FALSE(m.systemReduceMotion());
  REQUIRE(changes == 2);
}

TEST_CASE("Motion: easing tokens map to curves", "[motion]") {
  Motion m;
  REQUIRE(m.easingType("linear") == static_cast<int>(QEasingCurve::Linear));
  REQUIRE(m.easingType("standard") == static_cast<int>(QEasingCurve::OutCubic));
  REQUIRE(m.easingType("enter") == static_cast<int>(QEasingCurve::OutCubic));
  REQUIRE(m.easingType("exit") == static_cast<int>(QEasingCurve::InCubic));
  REQUIRE(m.easingType("emphasized") == static_cast<int>(QEasingCurve::OutQuint));
  REQUIRE(m.easingType("bounce") == static_cast<int>(QEasingCurve::OutBack));
  REQUIRE(m.easingType("nope") == static_cast<int>(QEasingCurve::OutCubic));
  REQUIRE(m.easing("standard").type() == QEasingCurve::OutCubic);
}

TEST_CASE("Motion: spring tokens and analytic values", "[motion]") {
  Motion m;
  const QVariantMap gentle = m.spring("gentle");
  REQUIRE(gentle.value("name").toString() == "gentle");
  REQUIRE(gentle.value("stiffness").toDouble() == Approx(170.0));
  REQUIRE(gentle.value("damping").toDouble() == Approx(22.0));
  REQUIRE(gentle.value("mass").toDouble() == Approx(1.0));
  for (const char* token : {"gentle", "snappy", "bouncy", "stiff"}) {
    const QVariantMap s = m.spring(token);
    REQUIRE(s.value("stiffness").toDouble() > 0.0);
    REQUIRE(s.value("damping").toDouble() > 0.0);
    REQUIRE(s.value("mass").toDouble() > 0.0);
    REQUIRE(m.springValue(token, 0.0) == Approx(0.0));
    REQUIRE(m.springValue(token, 5000.0) == Approx(1.0).margin(0.01));
  }
  REQUIRE(m.spring("unknown").value("name").toString() == "gentle");

  // Snappier token rises faster than gentle.
  REQUIRE(m.springValue("snappy", 40.0) > m.springValue("gentle", 40.0));
  // Bouncy underdamped spring overshoots before settling.
  bool overshoot = false;
  for (int t = 0; t <= 1200; t += 5) {
    if (m.springValue("bouncy", static_cast<double>(t)) > 1.01) {
      overshoot = true;
      break;
    }
  }
  REQUIRE(overshoot);
  // Mapping from/to is linear in the result.
  REQUIRE(m.springValue("gentle", 500.0, 10.0, 20.0) ==
          Approx(10.0 + 10.0 * m.springValue("gentle", 500.0)));
}

TEST_CASE("Motion: injected clock drives smooth progress and spring progress", "[motion]") {
  Motion m;
  qint64 fake_now = 5000;
  m.setClockForTest([&] { return fake_now; });
  REQUIRE(m.now() == 5000);

  const qint64 start = 5000;
  REQUIRE(m.progress("fast", start) == Approx(0.0));
  REQUIRE(m.progress("normal", start + 500) == Approx(0.0));  // before start clamps
  fake_now = 5060;
  REQUIRE(m.progress("fast", start) == Approx(0.5));
  REQUIRE(m.progress("fast", start + 30) == Approx(0.25));
  REQUIRE_FALSE(m.finished("fast", start));
  fake_now = 5120;
  REQUIRE(m.progress("fast", start) == Approx(1.0));
  REQUIRE(m.finished("fast", start));

  // Speed changes affect progress without changing the start timestamp.
  m.setSpeed(2.0);
  fake_now = 5060;
  REQUIRE(m.progress("fast", start) == Approx(1.0));
  REQUIRE(m.finished("fast", start));

  // reduceMotion completes immediately even before the start time.
  m.setConfigReduceMotion(true);
  REQUIRE(m.progress("fast", start + 9999) == Approx(1.0));
  REQUIRE(m.finished("fast", start + 9999));
  REQUIRE(m.springProgress("gentle", 0) == Approx(1.0));
  m.setConfigReduceMotion(false);

  // springProgress uses the injected clock.
  m.setSpeed(1.0);
  fake_now = 5040;
  const qint64 s0 = 5000;
  REQUIRE(m.springProgress("snappy", s0) == Approx(m.springValue("snappy", 40.0)));
  REQUIRE(m.springProgress("snappy", s0, 100.0, 200.0) ==
          Approx(m.springValue("snappy", 40.0, 100.0, 200.0)));

  // Color interpolation and smooth step helpers.
  const QColor mid = animatedColor(QColor(0, 0, 0, 0), QColor(100, 200, 50, 255), 0.5);
  REQUIRE(mid.red() == 50);
  REQUIRE(mid.green() == 100);
  REQUIRE(mid.blue() == 25);
  REQUIRE(mid.alpha() == 128);
  REQUIRE(animatedColor(Qt::black, Qt::white, 2.0) == QColor(255, 255, 255));
  REQUIRE(smoothStep(0.0) == Approx(0.0));
  REQUIRE(smoothStep(0.5) == Approx(0.5));
  REQUIRE(smoothStep(1.0) == Approx(1.0));
  REQUIRE(smoothStep(-1.0) == Approx(0.0));
  REQUIRE(smoothStep(2.0) == Approx(1.0));
  m.resetClockForTest();
}

TEST_CASE("Motion: exposed as the Prism.Motion QML singleton", "[motion][qml]") {
  registerMotionQmlType();
  Motion& m = Motion::instance();
  m.setConfigReduceMotion(false);
  m.setSystemReduceMotionForTest(false);
  m.setSpeed(1.0);

  QQmlEngine engine;
  QQmlComponent component(&engine);
  component.setData(
      "import QtQml\n"
      "import Prism 1.0\n"
      "QtObject {\n"
      "  property int fast: Motion.duration(\"fast\")\n"
      "  property int easing: Motion.easingType(\"standard\")\n"
      "  property real spring: Motion.springValue(\"gentle\", 0)\n"
      "}\n",
      QUrl(QStringLiteral("qrc:/motion_test.qml")));
  REQUIRE(component.status() == QQmlComponent::Ready);
  std::unique_ptr<QObject> obj(component.create());
  REQUIRE(obj != nullptr);
  REQUIRE(obj->property("fast").toInt() == 120);
  REQUIRE(obj->property("easing").toInt() == static_cast<int>(QEasingCurve::OutCubic));
  REQUIRE(obj->property("spring").toDouble() == Approx(0.0));
}

TEST_CASE("Motion: second QML engine still sees the singleton", "[motion][qml]") {
  registerMotionQmlType();
  Motion& m = Motion::instance();
  m.setConfigReduceMotion(false);
  m.setSystemReduceMotionForTest(false);
  m.setSpeed(0.25);
  for (int i = 0; i < 3; ++i) {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(
        "import QtQml\nimport Prism 1.0\nQtObject { property int fast: Motion.duration(\"fast\"); "
        "property int rev: Motion.revision }",
        QUrl(QStringLiteral("qrc:/motion_test_%1.qml").arg(i)));
    REQUIRE(component.status() == QQmlComponent::Ready);
    std::unique_ptr<QObject> obj(component.create());
    REQUIRE(obj != nullptr);
    INFO("engine " << i << " fast=" << obj->property("fast").toInt()
                   << " rev=" << obj->property("rev").toInt()
                   << " expect fast=" << m.duration("fast") << " rev=" << m.revision());
    REQUIRE(obj->property("fast").toInt() == m.duration("fast"));
    REQUIRE(obj->property("rev").toInt() == m.revision());
  }
  m.setSpeed(1.0);
}

TEST_CASE("Motion: per-frame token evaluation stays inside a 60fps budget", "[motion][perf]") {
  Motion m;
  qint64 fake_now = 0;
  m.setClockForTest([&] { return fake_now; });
  constexpr int kFrames = 2000;
  QElapsedTimer timer;
  timer.start();
  double acc = 0.0;
  for (int i = 0; i < kFrames; ++i) {
    fake_now = i * 16;
    const double p = m.progress("normal", fake_now - 500);
    const double s = m.springValue("bouncy", static_cast<double>((i * 7) % 600));
    const QColor c = animatedColor(QColor(0x12, 0x12, 0x16), QColor(0x2e, 0x34, 0x40), p);
    acc += p + s + smoothStep(p) + c.red() / 255.0;
    (void)m.duration("fast");
    (void)m.easingType("standard");
  }
  const double avg_ms = static_cast<double>(timer.nsecsElapsed()) / 1e6 / kFrames;
  REQUIRE(acc > 0.0);
  // The motion math portion of a frame must leave ample headroom in a 16.7ms
  // frame under debug/sanitizer builds; GPU compositing perf is measured
  // separately on target hardware.
  REQUIRE(avg_ms < 1.0);
  m.resetClockForTest();
}

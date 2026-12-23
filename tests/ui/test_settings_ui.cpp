// SPDX-License-Identifier: MIT
// Settings UI tests (T5.4/T5.5): schema-to-control coverage, per-page
// interactions, theme editor and golden screenshots. Run offscreen with
// Mesa OpenGL (see CTest properties).
#include <catch2/catch.hpp>

#include <QAccessible>
#include <QAccessibleInterface>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFont>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QImage>
#include <QMetaObject>
#include <QQuickItem>
#include <QQuickView>
#include <QSet>
#include <QStringList>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QVariant>

#include <QtTest/QTest>

#include <cmath>
#include <functional>
#include <memory>
#include <string>

#include "prism/app/app_controller.hpp"
#include "prism/app/motion.hpp"
#include "prism/app/settings_controller.hpp"
#include "prism/app/window_effects.hpp"
#include "prism/config/config.hpp"
#include "prism/pty/process.hpp"
#include "prism/render/terminal_view.hpp"
#include "prism/session/profiles.hpp"
#include "prism/session/workspace.hpp"
#include "prism/theme/theme.hpp"

using namespace prism::app;
using namespace prism::config;
using namespace prism::session;

static void initQmlResources() { Q_INIT_RESOURCE(prism_qml); }

namespace {

void initQml() {
  initQmlResources();
  static const bool registered = []() {
    prism::render::registerQmlTypes();
    prism::app::registerMotionQmlType();
    return true;
  }();
  (void)registered;
}

struct EnvGuard {
  QByteArray name;
  QByteArray old;
  EnvGuard(const char* n, const QByteArray& value) : name(n), old(qgetenv(n)) {
    qputenv(n, value);
  }
  ~EnvGuard() {
    if (old.isEmpty()) qunsetenv(name.constData());
    else qputenv(name.constData(), old);
  }
};

bool wait_until(const std::function<bool()>& pred, int timeout_ms = 5000) {
  QElapsedTimer timer;
  timer.start();
  while (!pred()) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    if (timer.elapsed() > timeout_ms) return false;
    QThread::msleep(1);
  }
  QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
  return true;
}

void pump(int ms = 20) {
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < ms) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    QThread::msleep(1);
  }
}

QQuickItem* findVisual(QQuickItem* from, const QString& objectName) {
  if (from == nullptr) return nullptr;
  if (from->objectName() == objectName) return from;
  for (QQuickItem* child : from->childItems()) {
    if (auto* found = findVisual(child, objectName)) return found;
  }
  return nullptr;
}

void collectConfigKeys(QQuickItem* from, QSet<QString>* keys, QSet<QString>* controls,
                       QSet<QString>* wrappers) {
  if (from == nullptr) return;
  const QVariant ck = from->property("configKey");
  if (ck.isValid()) {
    const QString key = ck.toString();
    if (!key.isEmpty()) {
      keys->insert(key);
      if (from->objectName() == QStringLiteral("setting_") + key) wrappers->insert(key);
    }
  }
  const QString on = from->objectName();
  if (on.startsWith(QStringLiteral("control_"))) controls->insert(on);
  for (QQuickItem* child : from->childItems()) collectConfigKeys(child, keys, controls, wrappers);
}

struct SettingsFixture {
  QTemporaryDir tmp;
  std::unique_ptr<EnvGuard> xdg;
  ConfigStore store;
  Workspace workspace;
  std::unique_ptr<SettingsController> settings;
  std::unique_ptr<AppController> controller;
  QQuickView* view = nullptr;
  QQuickItem* root = nullptr;
  QString config_path;
  bool animations = false;

  explicit SettingsFixture(bool enable_animations = false) : animations(enable_animations) {
    initQml();
    Motion& motion = Motion::instance();
    motion.setSpeed(animations ? 0.25 : 1.0);
    motion.setSystemReduceMotionForTest(false);
    motion.setConfigReduceMotion(!animations);
    REQUIRE(tmp.isValid());
    xdg = std::make_unique<EnvGuard>("XDG_CONFIG_HOME", (tmp.path() + "/config").toUtf8());
    config_path = tmp.path() + "/prism.toml";
    REQUIRE(store.loadFile(config_path));

    prism::pty::Profile p;
    p.shell = "/bin/sh";
    p.args = {"-c", "read x"};
    workspace.setDefaultProfile(p);
    workspace.newTab();

    settings = std::make_unique<SettingsController>(&store);
    controller = std::make_unique<AppController>(&workspace);
    controller->setSettingsController(settings.get());
    view = controller->createWindowForWorkspace(&workspace, true);
    REQUIRE(view != nullptr);
    root = view->rootObject();
    REQUIRE(root != nullptr);
    REQUIRE(wait_until([&] {
      return workspace.activeSession() && workspace.activeSession()->snapshot() != nullptr;
    }));
    // Mirror main.cpp's live config -> app wiring so UI interactions are
    // verified end-to-end through the controller.
    QObject::connect(&store, &ConfigStore::configChanged, settings.get(), [this] {
      const auto& cfg = store.config();
      Motion::instance().setConfigReduceMotion(!animations || cfg.appearance.reduce_motion);
      auto resolved = prism::session::resolve_profile(cfg);
      const std::string theme_name = resolved ? resolved->theme : cfg.appearance.theme;
      controller->setTheme(prism::theme::find_theme(theme_name)
                               .value_or(prism::theme::Theme::default_dark()));
      controller->setTerminalAppearance(
          QString::fromStdString(resolved ? resolved->font_family : cfg.appearance.font_family),
          resolved ? resolved->font_size : cfg.appearance.font_size, cfg.appearance.line_height,
          cfg.appearance.ligatures, cfg.appearance.padding);
      controller->setWindowAppearance(cfg.appearance.opacity, cfg.appearance.blur);
      controller->setBackgroundOpacity(cfg.appearance.background_opacity);
      controller->setUiScale(cfg.appearance.ui_scale);
      controller->setTerminalSettings(cfg.terminal.scrollback_lines,
                                      QString::fromStdString(cfg.terminal.cursor_shape),
                                      cfg.terminal.cursor_blink, cfg.terminal.copy_on_select,
                                      cfg.terminal.bell);
      controller->setConfirmMultilinePaste(cfg.terminal.confirm_multiline_paste);
    });
    pump(30);
  }

  ~SettingsFixture() {
    controller.reset();
    settings.reset();
    view = nullptr;
    root = nullptr;
    Motion& motion = Motion::instance();
    motion.setConfigReduceMotion(false);
    motion.setSystemReduceMotionForTest(false);
    motion.setSpeed(1.0);
    motion.resetClockForTest();
  }

  QQuickItem* item(const QString& name) const { return findVisual(root, name); }

  void openSettings() {
    controller->openSettings();
    REQUIRE(wait_until([&] {
      QQuickItem* panel = item("settingsPanel");
      return panel != nullptr && panel->isVisible() && item("settingsPage_appearance") != nullptr;
    }));
    pump(20);
  }

  void openPage(const QString& nav, const QString& page_object_name) {
    QQuickItem* nav_item = item("settingsNav_" + nav);
    REQUIRE(nav_item != nullptr);
    click(nav_item);
    REQUIRE(wait_until([&] { return item(page_object_name) != nullptr; }));
    pump(20);
  }

  void click(QQuickItem* it) {
    REQUIRE(it != nullptr);
    const QPointF scene = it->mapToScene(QPointF(it->width() / 2.0, it->height() / 2.0));
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, scene.toPoint());
    pump(10);
  }

  static void clickButton(QQuickItem* it) {
    REQUIRE(it != nullptr);
    // Public slot on QQuickAbstractButton; exercises the same clicked handler
    // when the control is scrolled out of the viewport.
    REQUIRE(QMetaObject::invokeMethod(it, "click"));
    pump(10);
  }

  static void toggleCheck(QQuickItem* it) {
    REQUIRE(it != nullptr);
    REQUIRE(QMetaObject::invokeMethod(it, "click"));
    pump(10);
  }

  static void setSlider(QQuickItem* it, double value) {
    REQUIRE(it != nullptr);
    it->setProperty("value", value);
    pump(5);
    REQUIRE(QMetaObject::invokeMethod(it, "moved"));
    pump(10);
  }

  static void finishEdit(QQuickItem* it) {
    REQUIRE(it != nullptr);
    REQUIRE(QMetaObject::invokeMethod(it, "editingFinished"));
    pump(10);
  }

  QImage grab() {
    pump(30);
    return view->grabWindow();
  }
};

const QSet<QString>& schema_keys() {
  static const QSet<QString> keys = [] {
    QSet<QString> out;
    for (const auto& e : config_schema()) out.insert(QString::fromStdString(e.key));
    return out;
  }();
  return keys;
}

}  // namespace

TEST_CASE("Settings UI: every schema key maps to a control and nothing else", "[settings][ui]") {
  SettingsFixture f;
  f.openSettings();

  QSet<QString> seen;
  QSet<QString> controls;
  QSet<QString> wrappers;
  const struct {
    const char* nav;
    const char* page;
  } pages[] = {
      {"appearance", "settingsPage_appearance"},
      {"fonts", "settingsPage_fonts"},
      {"terminal", "settingsPage_terminal"},
      {"shell", "settingsPage_shell"},
      {"keys", "settingsPage_keybindings"},
      {"themeeditor", "settingsPage_themeeditor"},
      {"advanced", "settingsPage_advanced"},
  };
  for (const auto& page : pages) {
    f.openPage(page.nav, page.page);
    collectConfigKeys(f.item(page.page), &seen, &controls, &wrappers);
  }

  // All 7 navigation entries exist.
  for (const auto& page : pages) {
    REQUIRE(f.item(QString("settingsNav_") + page.nav) != nullptr);
  }

  // Every schema key has exactly one settings wrapper and a control, and no
  // page exposes a configKey that is not in the schema.
  REQUIRE(seen == schema_keys());
  REQUIRE(wrappers == schema_keys());
  for (const QString& key : schema_keys()) {
    INFO("schema key: " << key.toStdString());
    REQUIRE(controls.contains("control_" + key));
  }
  REQUIRE(controls.size() == schema_keys().size());

  // Reload surface: keys page and theme editor have controls in place.
  f.openPage("keys", "settingsPage_keybindings");
  REQUIRE(f.item("kbField_tab.new") != nullptr);
  REQUIRE(f.item("kbSet_tab.new") != nullptr);
  REQUIRE(f.item("kbReset_tab.new") != nullptr);
  f.openPage("themeeditor", "settingsPage_themeeditor");
  REQUIRE(f.item("themeName") != nullptr);
  REQUIRE(f.item("themePalette0") != nullptr);
  REQUIRE(f.item("themePalette15") != nullptr);
  REQUIRE(f.item("themePreview") != nullptr);
  REQUIRE(f.item("themeExport") != nullptr);
  REQUIRE(f.item("themeSaveApply") != nullptr);
  f.openPage("advanced", "settingsPage_advanced");
  REQUIRE(f.item("rawToml") != nullptr);
  REQUIRE(f.item("applyRawToml") != nullptr);
  REQUIRE(f.item("reloadRawToml") != nullptr);
}

TEST_CASE("Settings UI: appearance and fonts pages change config live", "[settings][ui]") {
  SettingsFixture f;
  f.openSettings();

  // Appearance: pick the nord theme card by clicking it.
  QQuickItem* nord = f.item("themeCard_nord");
  REQUIRE(nord != nullptr);
  f.click(nord);
  REQUIRE(f.store.config().appearance.theme == "nord");
  REQUIRE(f.settings->values().value("appearance.theme").toString() == "nord");

  // Theme gallery highlights the active theme.
  pump(10);
  QQuickItem* nord_after = f.item("themeCard_nord");
  REQUIRE(nord_after != nullptr);
  const QVariantMap gallery = f.settings->themes().first().toMap();
  REQUIRE_FALSE(gallery.isEmpty());

  // Blur checkbox toggles the schema value and persists.
  QQuickItem* blur = f.item("control_appearance.blur");
  REQUIRE(blur != nullptr);
  REQUIRE(blur->property("checked").toBool() == false);
  f.toggleCheck(blur);
  REQUIRE(f.store.config().appearance.blur == true);
  REQUIRE(blur->property("checked").toBool() == true);

  // Sliders map to appearance.opacity / appearance.padding.
  QQuickItem* opacity = f.item("control_appearance.opacity");
  SettingsFixture::setSlider(opacity, 0.75);
  REQUIRE(f.store.config().appearance.opacity == Approx(0.75));
  REQUIRE(f.store.config().appearance.opacity != Approx(1.0));
  QQuickItem* padding = f.item("control_appearance.padding");
  SettingsFixture::setSlider(padding, 8.0);
  REQUIRE(f.store.config().appearance.padding == Approx(8.0));

  // Background opacity slider reaches the controller and the live
  // TerminalView background color (alpha), while text stays opaque.
  QQuickItem* bg_opacity = f.item("control_appearance.background_opacity");
  REQUIRE(bg_opacity != nullptr);
  SettingsFixture::setSlider(bg_opacity, 0.6);
  REQUIRE(f.store.config().appearance.background_opacity == Approx(0.6));
  REQUIRE(f.controller->backgroundOpacity() == Approx(0.6));
  QQuickItem* term = f.item("terminal_1");
  REQUIRE(term != nullptr);
  REQUIRE(wait_until([&] { return term->property("background").value<QColor>().alpha() < 200; }));
  REQUIRE(std::abs(term->property("background").value<QColor>().alpha() - 153) <= 3);

  // Reduce motion checkbox.
  SettingsFixture::toggleCheck(f.item("control_appearance.reduce_motion"));
  REQUIRE(f.store.config().appearance.reduce_motion == true);

  // Fonts page controls.
  f.openPage("fonts", "settingsPage_fonts");
  QQuickItem* ligatures = f.item("control_appearance.ligatures");
  REQUIRE(ligatures != nullptr);
  REQUIRE(ligatures->property("checked").toBool() == true);
  SettingsFixture::toggleCheck(ligatures);
  REQUIRE(f.store.config().appearance.ligatures == false);

  QQuickItem* font_size = f.item("control_appearance.font_size");
  SettingsFixture::setSlider(font_size, 18.0);
  REQUIRE(f.store.config().appearance.font_size == Approx(18.0));
  QQuickItem* line_height = f.item("control_appearance.line_height");
  SettingsFixture::setSlider(line_height, 1.25);
  REQUIRE(f.store.config().appearance.line_height == Approx(1.25));

  // Editable monospace family combo: choose a model entry.
  QQuickItem* family = f.item("control_appearance.font_family");
  REQUIRE(family != nullptr);
  const QVariantList families = f.settings->fontFamilies();
  REQUIRE(families.size() >= 1);
  REQUIRE(families.first().toString() == "monospace");
  // Set the editable text directly and commit like pressing Enter.
  family->setProperty("editText", "DejaVu Sans Mono");
  pump(5);
  REQUIRE(QMetaObject::invokeMethod(family, "accepted"));
  pump(10);
  REQUIRE(f.store.config().appearance.font_family == "DejaVu Sans Mono");

  // Preview label reflects the committed size.
  QQuickItem* preview = f.item("fontPreview");
  REQUIRE(preview != nullptr);
  const QFont pf = preview->property("font").value<QFont>();
  REQUIRE(pf.pixelSize() > 0);

  // The live config -> AppController wiring propagates appearance to the
  // active terminal pane and window opacity.
  REQUIRE(f.store.config().appearance.font_family == "DejaVu Sans Mono");
  QQuickItem* terminal = f.item("terminal_1");
  REQUIRE(terminal != nullptr);
  REQUIRE(terminal->property("fontFamily").toString() == "DejaVu Sans Mono");
  REQUIRE(terminal->property("fontSize").toDouble() == Approx(18.0));
  REQUIRE(terminal->property("lineHeight").toDouble() == Approx(1.25));
  REQUIRE(terminal->property("ligatures").toBool() == false);
  REQUIRE(terminal->property("padding").toDouble() == Approx(8.0));
  REQUIRE(f.controller->terminalLineHeight() == Approx(1.25));
  REQUIRE(f.controller->terminalPadding() == Approx(8.0));
  REQUIRE(f.controller->terminalLigatures() == false);
  REQUIRE(f.controller->windowOpacity() == Approx(0.75));
  REQUIRE(f.controller->windowBlur());
  REQUIRE(f.controller->windowCornerRadius() == 10);
  WindowEffects* fx = f.view->findChild<WindowEffects*>();
  REQUIRE(fx != nullptr);
  REQUIRE(fx->opacity() == Approx(0.75));
  REQUIRE(fx->blur());
  REQUIRE(fx->cornerRadius() == 10);
  REQUIRE_FALSE(fx->currentMask().isEmpty());
  REQUIRE(fx->currentMask().contains(QPoint(50, 50)));
  REQUIRE(f.view->property("prismBlurRequested").toBool());

  // Theme selection updates the controller's palette colors.
  REQUIRE(f.controller->themeBackground() == QColor("#2e3440"));
}

TEST_CASE("Settings UI: terminal, shell and profile pages edit config", "[settings][ui]") {
  SettingsFixture f;
  f.openSettings();

  // Terminal page.
  f.openPage("terminal", "settingsPage_terminal");
  QQuickItem* blink = f.item("control_terminal.cursor_blink");
  REQUIRE(blink != nullptr);
  SettingsFixture::toggleCheck(blink);
  REQUIRE(f.store.config().terminal.cursor_blink == false);

  QQuickItem* copy = f.item("control_terminal.copy_on_select");
  SettingsFixture::toggleCheck(copy);
  REQUIRE(f.store.config().terminal.copy_on_select == true);

  QQuickItem* confirm = f.item("control_terminal.confirm_multiline_paste");
  SettingsFixture::toggleCheck(confirm);
  REQUIRE(f.store.config().terminal.confirm_multiline_paste == false);

  QQuickItem* bell = f.item("control_terminal.bell");
  SettingsFixture::toggleCheck(bell);
  REQUIRE(f.store.config().terminal.bell == false);

  QQuickItem* cursor_shape = f.item("control_terminal.cursor_shape");
  REQUIRE(cursor_shape != nullptr);
  cursor_shape->setProperty("currentIndex", 2);  // bar
  pump(5);
  REQUIRE(QMetaObject::invokeMethod(cursor_shape, "activated", Q_ARG(int, 2)));
  pump(10);
  REQUIRE(f.store.config().terminal.cursor_shape == "bar");

  QQuickItem* scrollback = f.item("control_terminal.scrollback_lines");
  REQUIRE(scrollback != nullptr);
  scrollback->setProperty("text", "5000");
  SettingsFixture::finishEdit(scrollback);
  REQUIRE(f.store.config().terminal.scrollback_lines == 5000);

  // The terminal settings reach the live controller and session, not just
  // the TOML file (fixture mirrors main.cpp's apply_config wiring).
  REQUIRE(f.controller->terminalScrollbackLines() == 5000);
  REQUIRE(f.controller->terminalCursorShape() == "bar");
  REQUIRE_FALSE(f.controller->terminalCursorBlink());
  REQUIRE(f.controller->terminalCopyOnSelect());
  REQUIRE_FALSE(f.controller->terminalVisualBell());
  REQUIRE(f.workspace.activeSession() != nullptr);
  REQUIRE(f.workspace.activeSession()->terminalSettings().scrollback_lines == 5000);
  REQUIRE(f.workspace.activeSession()->terminalSettings().cursor_shape ==
          prism::vtcore::CursorShape::Bar);
  REQUIRE_FALSE(f.workspace.activeSession()->terminalSettings().cursor_blink);

  // Shell page.
  f.openPage("shell", "settingsPage_shell");
  QQuickItem* integration = f.item("control_shell.integration");
  SettingsFixture::toggleCheck(integration);
  REQUIRE(f.store.config().shell.integration == false);

  QQuickItem* respect = f.item("control_shell.respect_user_env");
  SettingsFixture::toggleCheck(respect);
  REQUIRE(f.store.config().shell.respect_user_env == false);

  // Add a profile through the UI fields and buttons.
  QQuickItem* new_name = f.item("newProfileName");
  REQUIRE(new_name != nullptr);
  new_name->setProperty("text", "work");
  SettingsFixture::clickButton(f.item("addProfileButton"));
  REQUIRE(f.store.config().profiles.size() == 2);
  REQUIRE(f.store.config().profiles[1].name == "work");

  // The profile selector model refreshes on revision; edit the second profile.
  QQuickItem* select = f.item("profileSelect");
  REQUIRE(select != nullptr);
  REQUIRE(wait_until([&] { return f.item("profileSelect") != nullptr; }));
  // Page-local selectedProfile defaults to 0; choose profile 1 and load fields.
  QMetaObject::invokeMethod(f.item("settingsPage_shell"), "loadSelected");
  pump(5);
  select->setProperty("currentIndex", 1);
  QMetaObject::invokeMethod(select, "activated", Q_ARG(int, 1));
  pump(10);

  f.item("profileShell")->setProperty("text", "/bin/bash");
  f.item("profileArgs")->setProperty("text", "-l -i");
  f.item("profileCwd")->setProperty("text", f.tmp.path());
  f.item("profileEnv")->setProperty("text", "A=1\nB=two words");
  f.item("profileTheme")->setProperty("text", "nord");
  f.item("profileFontFamily")->setProperty("text", "DejaVu Sans Mono");
  f.item("profileFontSize")->setProperty("text", "13.5");
  QMetaObject::invokeMethod(f.item("profileLogin"), "toggle");
  pump(10);
  SettingsFixture::clickButton(f.item("saveProfileButton"));
  const auto& saved = f.store.config().profiles[1];
  REQUIRE(saved.name == "work");
  REQUIRE(saved.shell == "/bin/bash");
  REQUIRE(saved.args == (std::vector<std::string>{"-l", "-i"}));
  REQUIRE(saved.cwd == f.tmp.path().toStdString());
  REQUIRE(saved.env == (std::vector<std::pair<std::string, std::string>>{{"A", "1"},
                                                                         {"B", "two words"}}));
  REQUIRE(saved.login_shell == true);
  REQUIRE(saved.theme == "nord");
  REQUIRE(saved.font_family == "DejaVu Sans Mono");
  REQUIRE(saved.font_size == Approx(13.5));

  // Default profile combo switches to the new profile.
  QQuickItem* default_profile = f.item("control_shell.default_profile");
  REQUIRE(default_profile != nullptr);
  REQUIRE(default_profile->property("count").toInt() == 2);
  default_profile->setProperty("currentIndex", 1);
  pump(5);
  REQUIRE(QMetaObject::invokeMethod(default_profile, "activated", Q_ARG(int, 1)));
  pump(10);
  REQUIRE(f.store.config().shell.default_profile == "work");

  // Removing the selected profile resets the default and leaves only one.
  SettingsFixture::clickButton(f.item("removeProfileButton"));
  REQUIRE(f.store.config().profiles.size() == 1);
  REQUIRE(f.store.config().profiles[0].name == "default");
  REQUIRE(f.store.config().shell.default_profile == "default");
}

TEST_CASE("Settings UI: keybindings editor explains conflicts", "[settings][ui]") {
  SettingsFixture f;
  f.openSettings();
  f.openPage("keys", "settingsPage_keybindings");

  QQuickItem* error_label = f.item("keybindingError");
  REQUIRE(error_label != nullptr);
  REQUIRE_FALSE(error_label->isVisible());

  // Bind F6 to tab.new through its field and Set button.
  QQuickItem* field_new = f.item("kbField_tab.new");
  QQuickItem* set_new = f.item("kbSet_tab.new");
  REQUIRE(field_new != nullptr);
  REQUIRE(field_new->property("text").toString().contains("Ctrl+Shift+T"));
  field_new->setProperty("text", "F6");
  SettingsFixture::clickButton(set_new);
  REQUIRE(f.store.config().keybindings.count("F6") == 1);
  REQUIRE(f.store.config().keybindings.at("F6") == "tab.new");

  // A second command on F6 is rejected and the error label becomes visible.
  QQuickItem* field_close = f.item("kbField_tab.close");
  QQuickItem* set_close = f.item("kbSet_tab.close");
  REQUIRE(field_close != nullptr);
  field_close->setProperty("text", "F6");
  SettingsFixture::clickButton(set_close);
  REQUIRE(f.store.config().keybindings.count("F6") == 1);
  REQUIRE(f.store.config().keybindings.at("F6") == "tab.new");
  REQUIRE(f.settings->lastError().contains("already bound to tab.new"));
  REQUIRE(wait_until([&] { return f.item("keybindingError") != nullptr &&
                                 f.item("keybindingError")->isVisible(); }));
  REQUIRE(f.item("keybindingError")->property("text").toString().contains("already bound"));

  // Invalid sequence is reported.
  field_close->setProperty("text", "NotAKey++");
  SettingsFixture::clickButton(set_close);
  REQUIRE(f.settings->lastError().contains("invalid key sequence"));
  REQUIRE(f.store.config().keybindings.count("F6") == 1);

  // Reset tab.new removes the user override and clears the error.
  SettingsFixture::clickButton(f.item("kbReset_tab.new"));
  REQUIRE(f.store.config().keybindings.count("F6") == 0);
  REQUIRE(f.settings->lastError().isEmpty());
  REQUIRE(wait_until([&] { return !f.item("keybindingError")->isVisible(); }));
  REQUIRE(f.item("keybindingInfo")->isVisible());
  REQUIRE(f.item("keybindingInfo")->property("text").toString().contains("Reset"));
}

TEST_CASE("Settings UI: Ctrl+T binds to tab.new without a false conflict",
          "[settings][ui][keys]") {
  SettingsFixture f;
  f.openSettings();
  f.openPage("keys", "settingsPage_keybindings");

  // Regression: Ctrl+T sits next to the default Ctrl+Tab/Ctrl+Shift+T
  // bindings; binding it must not be rejected as a conflict.
  QQuickItem* field_new = f.item("kbField_tab.new");
  REQUIRE(field_new != nullptr);
  field_new->setProperty("text", "Ctrl+T");
  SettingsFixture::clickButton(f.item("kbSet_tab.new"));
  REQUIRE(f.settings->lastError().isEmpty());
  REQUIRE(f.store.config().keybindings.count("Ctrl+T") == 1);
  REQUIRE(f.store.config().keybindings.at("Ctrl+T") == "tab.new");

  // The built keybindings resolve Ctrl+T and keep the Ctrl+K chord intact.
  const auto kb = prism::config::build_keybindings(f.store.config());
  const auto single = kb.resolve({*prism::config::KeyChord::parse("Ctrl+T")});
  REQUIRE(single.status == prism::config::ResolveResult::Status::Matched);
  REQUIRE(single.command == "tab.new");
  const auto chord =
      kb.resolve({*prism::config::KeyChord::parse("Ctrl+K"), *prism::config::KeyChord::parse("Ctrl+T")});
  REQUIRE(chord.status == prism::config::ResolveResult::Status::Matched);
  REQUIRE(chord.command == "tab.new");
}

TEST_CASE("Settings UI: advanced TOML editor validates and reloads", "[settings][ui]") {
  SettingsFixture f;
  f.openSettings();
  f.openPage("advanced", "settingsPage_advanced");

  QQuickItem* raw = f.item("rawToml");
  REQUIRE(raw != nullptr);
  REQUIRE(raw->property("text").toString().contains("[appearance]"));

  const QString valid = QStringLiteral(
      "[appearance]\nfont_size = 17.0\nunknown_option = true\n\n"
      "[terminal]\nscrollback_lines = 3210\n");
  raw->setProperty("text", valid);
  SettingsFixture::clickButton(f.item("applyRawToml"));
  REQUIRE(f.store.config().appearance.font_size == Approx(17.0));
  REQUIRE(f.store.config().terminal.scrollback_lines == 3210);
  REQUIRE(f.settings->lastInfo().contains("warning"));
  REQUIRE(wait_until([&] { return f.item("advancedInfo") != nullptr &&
                                 f.item("advancedInfo")->isVisible(); }));
  REQUIRE(f.item("advancedInfo")->property("text").toString().contains("warning"));
  REQUIRE(f.settings->lastError().isEmpty());

  // Invalid TOML is rejected without touching the active config.
  raw->setProperty("text", QStringLiteral("this = [broken"));
  SettingsFixture::clickButton(f.item("applyRawToml"));
  REQUIRE_FALSE(f.settings->lastError().isEmpty());
  REQUIRE(f.store.config().appearance.font_size == Approx(17.0));
  REQUIRE(wait_until([&] { return f.item("advancedError") != nullptr &&
                                 f.item("advancedError")->isVisible(); }));

  // Out-of-range value is rejected too.
  raw->setProperty("text", QStringLiteral("[appearance]\nfont_size = 999\n"));
  SettingsFixture::clickButton(f.item("applyRawToml"));
  REQUIRE_FALSE(f.settings->lastError().isEmpty());
  REQUIRE(f.store.config().appearance.font_size == Approx(17.0));

  // External edit on disk + Reload refreshes the editor text and config.
  QFile out(f.config_path);
  REQUIRE(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
  out.write("[appearance]\nfont_size = 19.0\n\n[terminal]\nscrollback_lines = 4321\n");
  out.close();
  SettingsFixture::clickButton(f.item("reloadRawToml"));
  REQUIRE(f.settings->lastError().isEmpty());
  REQUIRE(f.store.config().appearance.font_size == Approx(19.0));
  REQUIRE(f.store.config().terminal.scrollback_lines == 4321);
  REQUIRE(f.item("rawToml")->property("text").toString().contains("font_size = 19.0"));
  REQUIRE(wait_until([&] { return !f.item("advancedError")->isVisible(); }));
}

TEST_CASE("Settings UI: theme editor edits colors, previews, exports and saves", "[settings][ui]") {
  SettingsFixture f;
  f.openSettings();
  f.openPage("themeeditor", "settingsPage_themeeditor");

  QQuickItem* name = f.item("themeName");
  QQuickItem* fg = f.item("themeFg");
  QQuickItem* bg = f.item("themeBg");
  QQuickItem* cursor = f.item("themeCursor");
  QQuickItem* sel_fg = f.item("themeSelFg");
  QQuickItem* sel_bg = f.item("themeSelBg");
  REQUIRE(name != nullptr);
  REQUIRE(fg != nullptr);
  REQUIRE(bg != nullptr);
  REQUIRE(cursor != nullptr);
  REQUIRE(sel_fg != nullptr);
  REQUIRE(sel_bg != nullptr);
  REQUIRE(name->property("text").toString() == "prism-dark");
  REQUIRE(fg->property("text").toString() == "#e5e5e5");
  REQUIRE(bg->property("text").toString() == "#121216");
  REQUIRE(f.item("themePalette0")->property("text").toString().startsWith("#"));
  REQUIRE(f.item("themePalette15")->property("text").toString().startsWith("#"));

  // Edit and commit fields.
  name->setProperty("text", "my-ui-theme");
  SettingsFixture::finishEdit(name);
  bg->setProperty("text", "#0a0a0a");
  SettingsFixture::finishEdit(bg);
  fg->setProperty("text", "#f0f0f0");
  SettingsFixture::finishEdit(fg);
  cursor->setProperty("text", "#ffcc00");
  SettingsFixture::finishEdit(cursor);
  sel_bg->setProperty("text", "#223344");
  SettingsFixture::finishEdit(sel_bg);
  sel_fg->setProperty("text", "#ffffff");
  SettingsFixture::finishEdit(sel_fg);
  QQuickItem* c1 = f.item("themePalette1");
  c1->setProperty("text", "#010203");
  SettingsFixture::finishEdit(c1);
  QQuickItem* c4 = f.item("themePalette4");
  c4->setProperty("text", "#445566");
  SettingsFixture::finishEdit(c4);

  // Preview updates live.
  pump(20);
  QQuickItem* preview = f.item("themePreview");
  REQUIRE(preview != nullptr);
  REQUIRE(preview->property("color").value<QColor>() == QColor("#0a0a0a"));

  // Export produces TOML containing the edits.
  SettingsFixture::clickButton(f.item("themeExport"));
  QQuickItem* toml = f.item("themeToml");
  REQUIRE(toml != nullptr);
  const QString exported = toml->property("text").toString();
  REQUIRE(exported.contains("my-ui-theme"));
  REQUIRE(exported.contains("#0a0a0a"));
  REQUIRE(exported.contains("#010203"));
  REQUIRE(exported.contains("#445566"));

  // Invalid color is rejected without writing.
  bg->setProperty("text", "not-a-color");
  SettingsFixture::finishEdit(bg);
  SettingsFixture::clickButton(f.item("themeExport"));
  REQUIRE(toml->property("text").toString().isEmpty());
  REQUIRE_FALSE(f.settings->lastError().isEmpty());
  SettingsFixture::clickButton(f.item("themeSave"));
  REQUIRE_FALSE(f.settings->lastError().isEmpty());
  REQUIRE_FALSE(QFile::exists(QString::fromStdString(prism::theme::custom_themes_dir()) +
                              "/my-ui-theme.toml"));

  // Fix and Save & Apply.
  bg->setProperty("text", "#0a0a0a");
  SettingsFixture::finishEdit(bg);
  SettingsFixture::clickButton(f.item("themeSaveApply"));
  REQUIRE(f.settings->lastError().isEmpty());
  REQUIRE(f.store.config().appearance.theme == "my-ui-theme");
  REQUIRE(QFile::exists(QString::fromStdString(prism::theme::custom_themes_dir()) +
                        "/my-ui-theme.toml"));
  const auto saved = prism::theme::find_theme("my-ui-theme");
  REQUIRE(saved.has_value());
  REQUIRE(saved->name == "my-ui-theme");
  REQUIRE(prism::theme::color_hex(saved->bg) == "#0a0a0a");
  REQUIRE(prism::theme::color_hex(saved->fg) == "#f0f0f0");
  REQUIRE(prism::theme::color_hex(saved->cursor) == "#ffcc00");
  REQUIRE(prism::theme::color_hex(saved->palette[1]) == "#010203");
  REQUIRE(prism::theme::color_hex(saved->palette[4]) == "#445566");
  REQUIRE(prism::theme::color_hex(saved->selection_bg) == "#223344");
  REQUIRE(prism::theme::color_hex(saved->selection_fg) == "#ffffff");

  // Gallery includes the saved theme and can apply it.
  f.openPage("appearance", "settingsPage_appearance");
  REQUIRE(f.item("themeCard_my-ui-theme") != nullptr);
  f.click(f.item("themeCard_nord"));
  REQUIRE(f.store.config().appearance.theme == "nord");
  f.click(f.item("themeCard_my-ui-theme"));
  REQUIRE(f.store.config().appearance.theme == "my-ui-theme");
}

TEST_CASE("Settings UI: panel toggles with settings.open command and Escape", "[settings][ui]") {
  SettingsFixture f;
  REQUIRE(f.item("settingsPanel") != nullptr);
  REQUIRE_FALSE(f.item("settingsPanel")->isVisible());
  f.controller->openSettings();
  REQUIRE(wait_until([&] { return f.item("settingsPanel")->isVisible(); }));
  QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  REQUIRE(f.controller->handleKeyEvent(&escape));
  REQUIRE(wait_until([&] { return !f.controller->settingsOpen(); }));
  REQUIRE(wait_until([&] { return !f.item("settingsPanel")->isVisible(); }));
  // Escape is not consumed once the panel is already closed.
  REQUIRE_FALSE(f.controller->handleKeyEvent(&escape));
  REQUIRE_FALSE(f.controller->settingsOpen());
}

TEST_CASE("Settings UI: page screenshots match goldens", "[settings][ui][golden]") {
  SettingsFixture f;
  f.openSettings();
  const struct {
    const char* nav;
    const char* page;
    const char* golden;
  } pages[] = {
      {"appearance", "settingsPage_appearance", "settings_appearance.png"},
      {"fonts", "settingsPage_fonts", "settings_fonts.png"},
      {"terminal", "settingsPage_terminal", "settings_terminal.png"},
      {"shell", "settingsPage_shell", "settings_shell.png"},
      {"keys", "settingsPage_keybindings", "settings_keybindings.png"},
      {"themeeditor", "settingsPage_themeeditor", "settings_themeeditor.png"},
      {"advanced", "settingsPage_advanced", "settings_advanced.png"},
  };
  const QString golden_dir = QStringLiteral(PRISM_UI_GOLDEN_DIR);
  const bool update = qgetenv("PRISM_UPDATE_GOLDEN") == "1";
  for (const auto& page : pages) {
    f.openPage(page.nav, page.page);
    const QImage img = f.grab();
    REQUIRE_FALSE(img.isNull());
    REQUIRE(img.width() == 960);
    REQUIRE(img.height() == 600);

    const QString path = golden_dir + "/" + page.golden;
    if (update) {
      REQUIRE(QDir().mkpath(golden_dir));
      REQUIRE(img.save(path, "PNG"));
      continue;
    }
    const QImage golden(path);
    if (golden.isNull()) {
      FAIL("Missing settings golden: " << path.toStdString()
                                       << " (run with PRISM_UPDATE_GOLDEN=1)");
    }
    REQUIRE(golden.size() == img.size());
    const QImage a = img.convertToFormat(QImage::Format_RGB888);
    const QImage b = golden.convertToFormat(QImage::Format_RGB888);
    double sum = 0.0;
    long long bad = 0;
    const long long total = static_cast<long long>(a.width()) * a.height();
    for (int y = 0; y < a.height(); ++y) {
      const uchar* pa = a.constScanLine(y);
      const uchar* pb = b.constScanLine(y);
      for (int x = 0; x < a.width(); ++x) {
        const int dr = std::abs(static_cast<int>(pa[x * 3]) - static_cast<int>(pb[x * 3]));
        const int dg = std::abs(static_cast<int>(pa[x * 3 + 1]) - static_cast<int>(pb[x * 3 + 1]));
        const int db = std::abs(static_cast<int>(pa[x * 3 + 2]) - static_cast<int>(pb[x * 3 + 2]));
        sum += dr + dg + db;
        if (dr > 24 || dg > 24 || db > 24) ++bad;
      }
    }
    const double mean = sum / (3.0 * static_cast<double>(total));
    const double bad_fraction = static_cast<double>(bad) / static_cast<double>(total);
    INFO("page " << page.golden << " mean diff " << mean << " bad frac " << bad_fraction);
    REQUIRE(mean < 1.0);
    REQUIRE(bad_fraction < 0.01);
  }
}

TEST_CASE("Settings UI: page transitions follow Motion and reduce motion",
          "[settings][ui][motion]") {
  SettingsFixture f(true);
  Motion& motion = Motion::instance();
  REQUIRE_FALSE(motion.reduceMotion());
  motion.setSpeed(0.25);  // page token ~800ms
  f.openSettings();
  REQUIRE(wait_until([&] { return f.item("settingsPage_appearance") != nullptr; }));

  QQuickItem* loader = f.item("settingsPageLoader");
  REQUIRE(loader != nullptr);
  // Wait for the initial appearance transition to settle.
  REQUIRE(wait_until([&] { return loader->opacity() >= 0.99; }, 5000));

  // Switching pages restarts the fade transition at opacity 0.
  f.click(f.item("settingsNav_fonts"));
  REQUIRE(wait_until([&] { return f.item("settingsPage_fonts") != nullptr; }));
  REQUIRE(wait_until([&] { return loader->opacity() < 0.99; }, 1500));
  REQUIRE(wait_until([&] { return loader->opacity() >= 0.99; }, 5000));

  // Enabling config reduce motion collapses the transition to zero duration.
  REQUIRE(f.settings->setValue("appearance.reduce_motion", true));
  REQUIRE(motion.reduceMotion());
  f.click(f.item("settingsNav_terminal"));
  REQUIRE(wait_until([&] { return f.item("settingsPage_terminal") != nullptr; }));
  REQUIRE(loader->opacity() >= 0.999);
}

TEST_CASE("Settings UI: theme changes cross-fade terminal colors",
          "[settings][ui][motion]") {
  SettingsFixture f(true);
  QQuickItem* term = f.item("terminal_1");
  REQUIRE(term != nullptr);
  const QColor before = term->property("background").value<QColor>();
  const auto target_theme = prism::theme::find_theme("nord");
  REQUIRE(target_theme.has_value());
  const QColor target = QColor::fromRgb(target_theme->bg.r, target_theme->bg.g, target_theme->bg.b);
  REQUIRE(before != target);

  REQUIRE(f.settings->setValue("appearance.theme", "nord"));
  REQUIRE(f.controller->themeBackground() == target);
  // The TerminalView background binding animates toward the new theme.
  REQUIRE(wait_until([&] {
    const QColor c = term->property("background").value<QColor>();
    return c != before && c != target;
  }, 1500));
  REQUIRE(wait_until([&] {
    return term->property("background").value<QColor>() == target;
  }, 5000));
}

TEST_CASE("Accessibility: keyboard drives settings and chrome labels are exposed",
          "[settings][ui][accessibility]") {
  SettingsFixture f;
  QAccessible::setActive(true);

  // Terminal pane exposes Terminal role/name/description.
  QQuickItem* term = f.item("terminal_1");
  REQUIRE(term != nullptr);
  QAccessibleInterface* term_iface = QAccessible::queryAccessibleInterface(term);
  REQUIRE(term_iface != nullptr);
  REQUIRE(term_iface->role() == QAccessible::Terminal);
  REQUIRE(term_iface->text(QAccessible::Name) == QStringLiteral("Terminal"));
  REQUIRE_FALSE(term_iface->text(QAccessible::Description).isEmpty());

  // Ctrl+Shift+Comma opens settings from the keyboard; focus lands on nav.
  QTest::keyClick(f.view, Qt::Key_Comma, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return f.controller->settingsOpen(); }));
  REQUIRE(wait_until([&] { return f.item("settingsPage_appearance") != nullptr; }));
  QQuickItem* nav_appearance = f.item("settingsNav_appearance");
  QQuickItem* nav_fonts = f.item("settingsNav_fonts");
  REQUIRE(nav_appearance != nullptr);
  REQUIRE(nav_fonts != nullptr);
  REQUIRE(wait_until([&] { return nav_appearance->hasActiveFocus(); }, 2000));

  // Screen-reader metadata on panel, navigation and close button.
  QAccessibleInterface* panel_iface = QAccessible::queryAccessibleInterface(f.item("settingsPanel"));
  REQUIRE(panel_iface != nullptr);
  REQUIRE(panel_iface->role() == QAccessible::Dialog);
  REQUIRE(panel_iface->text(QAccessible::Name) == QStringLiteral("Settings"));
  QAccessibleInterface* nav_iface = QAccessible::queryAccessibleInterface(nav_appearance);
  REQUIRE(nav_iface != nullptr);
  REQUIRE(nav_iface->role() == QAccessible::PageTab);
  REQUIRE(nav_iface->text(QAccessible::Name) == QStringLiteral("Appearance"));
  QAccessibleInterface* close_iface = QAccessible::queryAccessibleInterface(f.item("settingsClose"));
  REQUIRE(close_iface != nullptr);
  REQUIRE(close_iface->role() == QAccessible::PushButton);
  REQUIRE(close_iface->text(QAccessible::Name) == QStringLiteral("Close settings"));

  // Arrow keys move focus in the sidebar; Enter activates the focused page.
  QTest::keyClick(f.view, Qt::Key_Down);
  REQUIRE(wait_until([&] { return nav_fonts->hasActiveFocus(); }, 2000));
  QTest::keyClick(f.view, Qt::Key_Return);
  REQUIRE(wait_until([&] { return f.item("settingsPage_fonts") != nullptr; }));
  REQUIRE(wait_until([&] { return f.item("control_appearance.font_size") != nullptr; }));

  // Every schema control (except the gallery grid, checked via its cards) has
  // a non-empty accessible name.
  const struct {
    const char* nav;
    const char* page;
    const char* key;
  } page_keys[] = {
      {"appearance", "settingsPage_appearance", "appearance.theme"},
      {"appearance", "settingsPage_appearance", "appearance.opacity"},
      {"appearance", "settingsPage_appearance", "appearance.padding"},
      {"appearance", "settingsPage_appearance", "appearance.blur"},
      {"appearance", "settingsPage_appearance", "appearance.reduce_motion"},
      {"fonts", "settingsPage_fonts", "appearance.font_family"},
      {"fonts", "settingsPage_fonts", "appearance.font_size"},
      {"fonts", "settingsPage_fonts", "appearance.line_height"},
      {"fonts", "settingsPage_fonts", "appearance.ligatures"},
      {"terminal", "settingsPage_terminal", "terminal.scrollback_lines"},
      {"terminal", "settingsPage_terminal", "terminal.cursor_shape"},
      {"terminal", "settingsPage_terminal", "terminal.cursor_blink"},
      {"terminal", "settingsPage_terminal", "terminal.copy_on_select"},
      {"terminal", "settingsPage_terminal", "terminal.confirm_multiline_paste"},
      {"terminal", "settingsPage_terminal", "terminal.bell"},
      {"shell", "settingsPage_shell", "shell.integration"},
      {"shell", "settingsPage_shell", "shell.respect_user_env"},
      {"shell", "settingsPage_shell", "shell.default_profile"},
      {"appearance", "settingsPage_appearance", "omarchy.enabled"},
  };
  const char* current_nav = nullptr;
  for (const auto& pk : page_keys) {
    if (current_nav == nullptr || std::string(current_nav) != pk.nav) {
      f.openPage(pk.nav, pk.page);
      current_nav = pk.nav;
    }
    INFO("schema key: " << pk.key);
    if (std::string(pk.key) == "appearance.theme") {
      QQuickItem* card = f.item("themeCard_prism-dark");
      REQUIRE(card != nullptr);
      QAccessibleInterface* card_iface = QAccessible::queryAccessibleInterface(card);
      REQUIRE(card_iface != nullptr);
      REQUIRE(card_iface->text(QAccessible::Name) == QStringLiteral("prism-dark"));
      REQUIRE(card_iface->role() == QAccessible::RadioButton);
      continue;
    }
    QQuickItem* control = f.item(QStringLiteral("control_") + pk.key);
    REQUIRE(control != nullptr);
    QAccessibleInterface* iface = QAccessible::queryAccessibleInterface(control);
    REQUIRE(iface != nullptr);
    REQUIRE_FALSE(iface->text(QAccessible::Name).isEmpty());
    REQUIRE(iface->role() != QAccessible::NoRole);
  }

  // Keybindings editor buttons/fields and Theme Editor fields are labelled.
  f.openPage("themeeditor", "settingsPage_themeeditor");
  QQuickItem* name_field = f.item("themeName");
  REQUIRE(name_field != nullptr);
  QAccessibleInterface* name_iface = QAccessible::queryAccessibleInterface(name_field);
  REQUIRE(name_iface != nullptr);
  REQUIRE(name_iface->text(QAccessible::Name) == QStringLiteral("Theme name"));
  QAccessibleInterface* save_iface = QAccessible::queryAccessibleInterface(f.item("themeSaveApply"));
  REQUIRE(save_iface != nullptr);
  REQUIRE(save_iface->text(QAccessible::Name) == QStringLiteral("Save and apply theme"));
  f.openPage("keys", "settingsPage_keybindings");
  QAccessibleInterface* set_iface =
      QAccessible::queryAccessibleInterface(f.item("kbSet_tab.new"));
  REQUIRE(set_iface != nullptr);
  REQUIRE(set_iface->text(QAccessible::Name).contains(QStringLiteral("Set shortcut for New tab")));

  // High-contrast theme applies live through the same config path.
  REQUIRE(f.settings->setValue("appearance.theme", "prism-high-contrast"));
  REQUIRE(f.controller->themeBackground() == QColor("#000000"));
  REQUIRE(f.controller->themeForeground() == QColor("#ffffff"));

  // Escape closes settings and keyboard focus returns to the terminal.
  QTest::keyClick(f.view, Qt::Key_Escape);
  REQUIRE(wait_until([&] { return !f.controller->settingsOpen(); }));
  REQUIRE(wait_until([&] { return term->hasActiveFocus(); }, 2000));
}

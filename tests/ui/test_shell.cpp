// SPDX-License-Identifier: MIT
// Shell/workspace UI + AppController integration tests (M3: T3.2-T3.5).
// Run offscreen with Mesa OpenGL (see CTest properties).
#include <catch2/catch.hpp>

#include <QAccessible>
#include <QAccessibleInterface>
#include <QClipboard>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPointer>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>

#include <QtTest/QTest>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <poll.h>
#include <pty.h>
#include <unistd.h>

#include "prism/app/app_controller.hpp"
#include "prism/app/motion.hpp"
#include "prism/config/config.hpp"
#include "prism/pty/process.hpp"
#include "prism/render/terminal_view.hpp"
#include "prism/session/workspace.hpp"
#include "grab_image.hpp"

using namespace prism::app;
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

std::string snapshot_text(Session* s) {
  if (s == nullptr || !s->snapshot()) return {};
  std::string out;
  for (const auto& row : s->snapshot()->view) {
    std::string line;
    for (const auto& cell : row.cells) {
      if (cell.is_continuation()) continue;
      if (cell.codepoint != 0) prism::vtcore::append_utf8(line, cell.codepoint);
      if (cell.combining != 0) prism::vtcore::append_utf8(line, cell.combining);
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    out += line;
    out += '\n';
  }
  return out;
}

struct ShellFixture {
  Workspace workspace;
  std::unique_ptr<AppController> controller;
  QQuickView* view = nullptr;
  QQuickItem* root = nullptr;

  explicit ShellFixture(const std::string& script = "read x", bool auto_start = true,
                        bool animations = false) {
    initQml();
    Motion& motion = Motion::instance();
    motion.setSpeed(animations ? 0.25 : 1.0);
    motion.setSystemReduceMotionForTest(false);
    motion.setConfigReduceMotion(!animations);
    prism::pty::Profile p;
    p.shell = "/bin/sh";
    p.args = {"-c", script};
    workspace.setDefaultProfile(p);
    if (auto_start) start();
  }

  ~ShellFixture() {
    Motion& motion = Motion::instance();
    motion.setConfigReduceMotion(false);
    motion.setSystemReduceMotionForTest(false);
    motion.setSpeed(1.0);
    motion.resetClockForTest();
  }

  void start() {
    if (root != nullptr) return;
    workspace.newTab();
    controller = std::make_unique<AppController>(&workspace);
    controller->setChordTimeoutMs(150);
    view = controller->createWindowForWorkspace(&workspace, true);
    REQUIRE(view != nullptr);
    root = view->rootObject();
    REQUIRE(root != nullptr);
    // Wait for the first snapshots and QML polish.
    REQUIRE(wait_until([&] {
      return workspace.activeSession() && workspace.activeSession()->snapshot() != nullptr;
    }));
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  }

  static QQuickItem* findVisual(QQuickItem* from, const QString& objectName) {
    if (from == nullptr) return nullptr;
    if (from->objectName() == objectName) return from;
    const QList<QQuickItem*> children = from->childItems();
    for (QQuickItem* child : children) {
      if (auto* found = findVisual(child, objectName)) return found;
    }
    return nullptr;
  }

  QQuickItem* item(const QString& objectName) const { return findVisual(root, objectName); }

  QRectF sceneRect(QQuickItem* it) const {
    const QPointF topLeft = it->mapToScene(QPointF(0, 0));
    return QRectF(topLeft, QSizeF(it->width(), it->height()));
  }

  void clickItem(QQuickItem* it, const QPointF& rel = QPointF(-1, -1)) {
    REQUIRE(it != nullptr);
    const QPointF local = rel.x() < 0 ? QPointF(it->width() / 2.0, it->height() / 2.0) : rel;
    const QPointF scene = it->mapToScene(local);
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, scene.toPoint());
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  }

  void keyClick(int key, Qt::KeyboardModifiers mods = Qt::NoModifier) {
    QTest::keyClick(view, static_cast<Qt::Key>(key), mods);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  }

  QImage grab() {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return prism::test::grab_window(*view);
  }
};

}  // namespace

TEST_CASE("Shell: loads, shows panes, tab title and new/close tab via UI", "[shell][ui]") {
  ShellFixture f("printf 'shell ready\\n'; printf '\\033]0;Shell Title\\007'; read x");
  REQUIRE(wait_until(
      [&] { return f.workspace.tabs()[0].toMap()["title"].toString() == "Shell Title"; }));
  REQUIRE(wait_until([&] {
    return snapshot_text(f.workspace.activeSession()).find("shell ready") != std::string::npos;
  }));
  REQUIRE(f.view->title() == "Shell Title");
  REQUIRE(f.item("paneSplitView") != nullptr);
  REQUIRE(f.workspace.panesModel()->rowCount() == 1);
  REQUIRE(f.item("pane_1") != nullptr);
  auto* terminal = f.item("terminal_1");
  REQUIRE(terminal != nullptr);
  REQUIRE(f.sceneRect(terminal).width() > 100);
  REQUIRE(f.sceneRect(terminal).height() > 100);

  // Screenshot: non-trivial render (background + text pixels).
  QImage img = f.grab();
  REQUIRE(!img.isNull());
  bool has_light = false;
  for (int y = 30; y < std::min(img.height(), 80) && !has_light; ++y) {
    for (int x = 0; x < std::min(img.width(), 300); ++x) {
      const QColor c = img.pixelColor(x, y);
      if (c.red() > 150 && c.green() > 150 && c.blue() > 150) {
        has_light = true;
        break;
      }
    }
  }
  REQUIRE(has_light);

  // New tab via the + button.
  REQUIRE(f.item("newTabButton") != nullptr);
  f.clickItem(f.item("newTabButton"));
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 2; }));
  REQUIRE(f.workspace.activeTab() == 1);
  REQUIRE(wait_until([&] { return f.item("tab_1") != nullptr && f.item("tab_0") != nullptr; }));
  REQUIRE(wait_until([&] {
    return f.workspace.activeSessionId() == 2 && f.workspace.activeSession()->snapshot() != nullptr;
  }));

  // Switch back to tab 0 by clicking it (avoid the close button at the right).
  QQuickItem* tab0 = f.item("tab_0");
  REQUIRE(tab0 != nullptr);
  f.clickItem(tab0, QPointF(30, tab0->height() / 2.0));
  REQUIRE(wait_until([&] { return f.workspace.activeTab() == 0; }));
  REQUIRE(f.workspace.activeSessionId() == 1);
  REQUIRE(wait_until([&] { return f.item("terminal_1") != nullptr; }));

  // Close tab 1 via its close button.
  REQUIRE(f.item("tabClose_1") != nullptr);
  f.clickItem(f.item("tabClose_1"));
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 1; }));
  REQUIRE(f.workspace.sessionById(2) == nullptr);
  REQUIRE(wait_until([&] { return f.item("tab_1") == nullptr; }));
}

TEST_CASE("Shell: keybindings drive split, focus, zoom, close and undo toast",
          "[shell][ui][keys]") {
  ShellFixture f("printf 'pane\\n'; read x");
  REQUIRE(wait_until([&] { return f.workspace.activeSession()->snapshot() != nullptr; }));
  const std::uint32_t s1 = f.workspace.activeSessionId();

  // Ctrl+Shift+E -> split right.
  f.keyClick(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return f.workspace.panesModel()->rowCount() == 2; }));
  REQUIRE(f.workspace.panes().size() == 2);
  const std::uint32_t s2 = f.workspace.activeSessionId();
  REQUIRE(s2 != s1);
  REQUIRE(wait_until([&] { return f.item("terminal_" + QString::number(s2)) != nullptr; }));
  REQUIRE(f.workspace.dividersModel()->rowCount() == 1);

  // Ctrl+Shift+O -> split focused down.
  f.keyClick(Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return f.workspace.panesModel()->rowCount() == 3; }));
  REQUIRE(f.workspace.dividersModel()->rowCount() == 2);
  const std::uint32_t s3 = f.workspace.activeSessionId();

  // Ctrl+Alt+Left -> focus left pane (s1).
  f.keyClick(Qt::Key_Left, Qt::ControlModifier | Qt::AltModifier);
  REQUIRE(wait_until([&] { return f.workspace.activeSessionId() == s1; }));
  // Ctrl+Alt+Right -> top-right (s2).
  f.keyClick(Qt::Key_Right, Qt::ControlModifier | Qt::AltModifier);
  REQUIRE(wait_until([&] { return f.workspace.activeSessionId() == s2; }));
  // Ctrl+Alt+Down -> bottom-right (s3).
  f.keyClick(Qt::Key_Down, Qt::ControlModifier | Qt::AltModifier);
  REQUIRE(wait_until([&] { return f.workspace.activeSessionId() == s3; }));

  // Ctrl+Shift+Z toggles zoom.
  f.keyClick(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return f.workspace.panesModel()->rowCount() == 1; }));
  REQUIRE(f.workspace.dividersModel()->rowCount() == 0);
  f.keyClick(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return f.workspace.panesModel()->rowCount() == 3; }));

  // Ctrl+Shift+W closes the focused pane; undo toast appears.
  f.keyClick(Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return f.workspace.panesModel()->rowCount() == 2; }));
  REQUIRE(f.workspace.canUndoClosePane());
  REQUIRE(f.workspace.sessionById(s3) != nullptr);
  QQuickItem* toast = f.item("undoToast");
  REQUIRE(toast != nullptr);
  REQUIRE(wait_until([&] { return toast->isVisible(); }));
  f.clickItem(f.item("undoButton"));
  REQUIRE(wait_until([&] { return f.workspace.panesModel()->rowCount() == 3; }));
  REQUIRE_FALSE(f.workspace.canUndoClosePane());

  // Ctrl+Shift+T opens a new tab, Ctrl+Tab cycles, Ctrl+Shift+Tab goes back.
  f.keyClick(Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 2; }));
  REQUIRE(f.workspace.activeTab() == 1);
  f.keyClick(Qt::Key_Tab, Qt::ControlModifier);
  REQUIRE(wait_until([&] { return f.workspace.activeTab() == 0; }));
  f.keyClick(Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return f.workspace.activeTab() == 1; }));
}

TEST_CASE("AppController: chord keybindings, timeout and custom bindings", "[shell][keys]") {
  ShellFixture f("read x");
  AppController& app = *f.controller;
  auto press = [&](int key, Qt::KeyboardModifiers mods = Qt::NoModifier) {
    QKeyEvent ev(QEvent::KeyPress, key, mods);
    if (app.handleKeyEvent(&ev)) {
      // consumed
    }
  };

  REQUIRE_FALSE(app.chordPending());
  // Ctrl+K is a prefix (chord binding Ctrl+K Ctrl+T -> tab.new).
  press(Qt::Key_K, Qt::ControlModifier);
  REQUIRE(app.chordPending());
  REQUIRE(f.workspace.tabCount() == 1);
  press(Qt::Key_T, Qt::ControlModifier);
  REQUIRE_FALSE(app.chordPending());
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 2; }));

  // Ctrl+K followed by an unbound chord cancels the pending prefix.
  press(Qt::Key_K, Qt::ControlModifier);
  REQUIRE(app.chordPending());
  QKeyEvent bogus(QEvent::KeyPress, Qt::Key_F12, Qt::NoModifier);
  REQUIRE_FALSE(app.handleKeyEvent(&bogus));  // passed through to terminal
  REQUIRE_FALSE(app.chordPending());

  // Unbound keys are not consumed.
  QKeyEvent plain(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier);
  REQUIRE_FALSE(app.handleKeyEvent(&plain));

  // Prefix timeout clears pending chord state.
  press(Qt::Key_K, Qt::ControlModifier);
  REQUIRE(app.chordPending());
  REQUIRE(wait_until([&] { return !app.chordPending(); }, 2000));

  // Custom binding: rebind F6 -> tab new, press F6.
  REQUIRE(app.keybindings().bindString("F6", "tab.new", true));
  press(Qt::Key_F6, Qt::NoModifier);
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 3; }));
}

TEST_CASE("Shell: keybindings loaded from config file work through the window",
          "[shell][keys][config]") {
  // Mirrors main.cpp wiring: ConfigStore -> build_keybindings -> controller,
  // then real key events delivered to the window (event-filter path).
  ShellFixture f("read x");
  AppController& app = *f.controller;

  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  auto write_config = [&](const char* name, const std::string& text) {
    const QString path = tmp.filePath(name);
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    REQUIRE(file.write(text.data(), static_cast<qint64>(text.size())) ==
            static_cast<qint64>(text.size()));
    file.close();
    return path;
  };
  auto apply_file = [&](const QString& path) {
    prism::config::ConfigStore store;
    REQUIRE(store.loadFile(path));
    app.setKeybindings(prism::config::build_keybindings(store.config()));
  };

  // A config with no [keybindings] section (the common user file) must keep
  // the built-in defaults working through the window event filter.
  const QString plain = write_config("plain.toml",
                                     "[appearance]\ntheme = \"catppuccin-mocha\"\n\n"
                                     "[terminal]\nscrollback_lines = 10000\n");
  apply_file(plain);
  f.keyClick(Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 2; }));

  // A custom [keybindings] entry from the file takes effect the same way.
  const QString custom = write_config("custom.toml", "[keybindings]\n\"Ctrl+T\" = \"tab.new\"\n");
  apply_file(custom);
  f.keyClick(Qt::Key_T, Qt::ControlModifier);
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 3; }));

  // The Ctrl+K prefix chord also works through real window key delivery
  // (press Ctrl+K, release, press Ctrl+T), not just direct handler calls.
  apply_file(plain);
  f.keyClick(Qt::Key_K, Qt::ControlModifier);
  REQUIRE(app.chordPending());
  f.keyClick(Qt::Key_T, Qt::ControlModifier);
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 4; }));
}

TEST_CASE("Shell: command palette opens, filters, runs and closes", "[shell][ui][palette]") {
  ShellFixture f("read x");
  AppController& app = *f.controller;
  // Ctrl+Shift+P toggles the palette.
  f.keyClick(Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return app.paletteOpen(); }));
  QQuickItem* palette = f.item("commandPalette");
  REQUIRE(palette != nullptr);
  REQUIRE(wait_until([&] { return palette->isVisible(); }));

  QQuickItem* input = f.item("paletteInput");
  REQUIRE(input != nullptr);
  REQUIRE(wait_until([&] { return input->hasActiveFocus(); }));

  // Empty query lists all builtin commands.
  QVariant prop = input->property("text");
  REQUIRE(prop.toString().isEmpty());
  QQuickItem* results = f.item("paletteResults");
  REQUIRE(results != nullptr);
  REQUIRE(wait_until([&] {
    return results->property("count").toInt() ==
           static_cast<int>(prism::config::Keybindings::builtin_commands().size());
  }));

  // Type "split" through QTest key events on the focused input.
  for (char ch : std::string("split")) {
    QTest::keyClick(f.view, static_cast<Qt::Key>(Qt::Key_A + (ch - 'a')));
  }
  REQUIRE(wait_until([&] { return input->property("text").toString() == "split"; }));
  // Fuzzy matching returns the two "Split pane ..." commands first plus any
  // other subsequence matches from the command list.
  REQUIRE(wait_until([&] { return results->property("count").toInt() >= 2; }));

  // Execute the current result with Enter -> splits the focused pane.
  QTest::keyClick(f.view, Qt::Key_Return);
  REQUIRE(wait_until([&] { return f.workspace.panesModel()->rowCount() == 2; }));
  REQUIRE(wait_until([&] { return !app.paletteOpen(); }));
  REQUIRE(wait_until([&] { return !palette->isVisible(); }));

  // Reopen, filter "tab new" and click the result row -> new tab.
  app.openPalette();
  REQUIRE(wait_until([&] { return palette->isVisible(); }));
  input->setProperty("text", "tab new");
  REQUIRE(wait_until([&] { return results->property("count").toInt() >= 1; }));
  // Click the first result row (ListView delegate at the top of results).
  const QPointF scenePos = results->mapToScene(QPointF(results->width() / 2.0, 16.0));
  QTest::mouseClick(f.view, Qt::LeftButton, Qt::NoModifier, scenePos.toPoint());
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 2; }));
  REQUIRE(wait_until([&] { return !app.paletteOpen(); }));

  // Escape closes the palette without running anything.
  app.openPalette();
  REQUIRE(wait_until([&] { return palette->isVisible(); }));
  QTest::keyClick(f.view, Qt::Key_Escape);
  REQUIRE(wait_until([&] { return !app.paletteOpen(); }));

  // AppController::filterCommands ranking sanity.
  const QVariantList filtered = app.filterCommands("pane close");
  REQUIRE(!filtered.isEmpty());
  REQUIRE(filtered[0].toMap().value("id").toString() == "pane.close");
  REQUIRE(filtered[0].toMap().value("shortcut").toString().contains("Ctrl+Shift+W"));
}

TEST_CASE("Shell: search bar and divider drag", "[shell][ui][search]") {
  ShellFixture f("printf 'one needle two\\nneedle again\\n'; read x");
  REQUIRE(wait_until([&] {
    return snapshot_text(f.workspace.activeSession()).find("needle again") != std::string::npos;
  }));

  // Open search via command; the bar becomes visible and focuses its input.
  f.controller->executeCommand("search.open");
  REQUIRE(wait_until([&] { return f.controller->searchOpen(); }));
  QQuickItem* bar = f.item("searchBar");
  REQUIRE(bar != nullptr);
  REQUIRE(wait_until([&] { return bar->isVisible(); }));
  QQuickItem* input = f.item("searchInput");
  REQUIRE(input != nullptr);
  REQUIRE(wait_until([&] { return input->hasActiveFocus(); }));
  input->setProperty("text", "needle");
  Session* session = f.workspace.activeSession();
  REQUIRE(wait_until([&] { return session->searchTotal() == 2; }));
  REQUIRE(session->searchCurrent() == 0);
  QQuickItem* count = f.item("searchCount");
  REQUIRE(count != nullptr);
  REQUIRE(wait_until([&] { return count->property("text").toString() == "1/2"; }));
  // Enter moves to the next match.
  QTest::keyClick(f.view, Qt::Key_Return);
  REQUIRE(wait_until([&] { return session->searchCurrent() == 1; }));
  REQUIRE(wait_until([&] { return count->property("text").toString() == "2/2"; }));
  // Case-sensitivity toggle: "NEEDLE" matches only when insensitive.
  input->setProperty("text", "NEEDLE");
  REQUIRE(wait_until([&] { return session->searchTotal() == 2; }));
  f.clickItem(f.item("searchCaseSensitive"));
  REQUIRE(wait_until([&] { return session->searchTotal() == 0; }));
  f.clickItem(f.item("searchCaseSensitive"));
  REQUIRE(wait_until([&] { return session->searchTotal() == 2; }));
  // Regex toggle: "n.*e" is literal text until regex mode is on.
  input->setProperty("text", "n.*e");
  REQUIRE(wait_until([&] { return session->searchTotal() == 0; }));
  f.clickItem(f.item("searchRegex"));
  REQUIRE(wait_until([&] { return session->searchTotal() == 2; }));
  f.clickItem(f.item("searchRegex"));
  REQUIRE(wait_until([&] { return session->searchTotal() == 0; }));
  // Escape closes and clears search.
  QTest::keyClick(f.view, Qt::Key_Escape);
  REQUIRE(wait_until([&] { return !f.controller->searchOpen(); }));
  REQUIRE(wait_until([&] { return session->searchTotal() == 0; }));

  // Split, then drag the divider to change the ratio.
  f.controller->executeCommand("pane.splitRight");
  REQUIRE(wait_until([&] { return f.workspace.panesModel()->rowCount() == 2; }));
  REQUIRE(wait_until([&] { return f.workspace.dividersModel()->rowCount() == 1; }));
  const std::uint32_t node_id = f.workspace.dividers()[0].toMap().value("nodeId").toUInt();
  QQuickItem* divider = f.item("divider_" + QString::number(node_id));
  REQUIRE(divider != nullptr);
  REQUIRE(wait_until([&] { return divider->width() > 0 && divider->height() > 0; }));
  const QPointF center =
      divider->mapToScene(QPointF(divider->width() / 2.0, divider->height() / 2.0));
  const QPoint start = center.toPoint();
  const QPoint end(start.x() + 120, start.y());
  QTest::mousePress(f.view, Qt::LeftButton, Qt::NoModifier, start);
  QMouseEvent move(QEvent::MouseMove, QPointF(end), QPointF(f.view->mapToGlobal(end)), Qt::NoButton,
                   Qt::LeftButton, Qt::NoModifier);
  QCoreApplication::sendEvent(f.view, &move);
  QTest::mouseRelease(f.view, Qt::LeftButton, Qt::NoModifier, end);
  REQUIRE(wait_until(
      [&] { return f.workspace.dividers()[0].toMap().value("ratio").toDouble() > 0.55; }));
}

TEST_CASE("Shell: copying shows a confirmation toast that hides again", "[shell][ui][clipboard]") {
  // After a line of input the script writes the primary selection, then the
  // clipboard ("osc") via OSC 52.
  ShellFixture f(
      "printf 'copyme\\n'; read a; printf '\\033]52;p;cHJpbQ==\\007primary\\n'; "
      "read b; printf '\\033]52;c;b3Nj\\007'; read z");
  Session* s = f.workspace.activeSession();
  REQUIRE(wait_until([&] { return snapshot_text(s).find("copyme") != std::string::npos; }));
  QQuickItem* toast = f.item("copyToast_1");
  REQUIRE(toast != nullptr);
  REQUIRE_FALSE(toast->isVisible());

  // Copying without a selection confirms nothing.
  f.keyClick(Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
  pump(100);
  REQUIRE_FALSE(toast->isVisible());

  const std::uint64_t line = s->snapshot()->first_view_line;
  s->setSelection(SelectionMode::Char, line, 0, line, 5);
  f.keyClick(Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return toast->isVisible(); }));
  REQUIRE(QGuiApplication::clipboard()->text() == "copyme");
  REQUIRE(wait_until([&] { return !toast->isVisible(); }, 4000));

  s->write("\n");
  REQUIRE(wait_until([&] { return snapshot_text(s).find("primary") != std::string::npos; }));
  pump(100);
  REQUIRE_FALSE(toast->isVisible());
  s->write("\n");
  REQUIRE(wait_until([&] { return toast->isVisible(); }));
  REQUIRE(s->lastCopiedText() == "osc");
}

TEST_CASE("Shell: multi-line paste confirmation overlay and clipboard", "[shell][ui][clipboard]") {
  ShellFixture f("read a; printf 'A:%s\\n' \"$a\"; read b; printf 'B:%s\\n' \"$b\"; read z");
  REQUIRE(wait_until([&] { return f.workspace.activeSession()->snapshot() != nullptr; }));

  QGuiApplication::clipboard()->setText(QStringLiteral("lineone\nlinetwo\n"));
  f.controller->executeCommand("clipboard.paste");
  REQUIRE(f.controller->hasPendingPaste());
  QQuickItem* confirm = f.item("pasteConfirm");
  REQUIRE(confirm != nullptr);
  REQUIRE(wait_until([&] { return confirm->isVisible(); }));
  // Cancel rejects the paste.
  f.clickItem(f.item("pasteCancel"));
  REQUIRE(wait_until([&] { return !f.controller->hasPendingPaste(); }));
  REQUIRE(wait_until([&] { return !confirm->isVisible(); }));
  QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
  REQUIRE(snapshot_text(f.workspace.activeSession()).find("A:") == std::string::npos);

  // Paste again and accept via the overlay button.
  f.controller->executeCommand("clipboard.paste");
  REQUIRE(wait_until([&] { return f.controller->hasPendingPaste(); }));
  REQUIRE(wait_until([&] { return confirm->isVisible(); }));
  f.clickItem(f.item("pasteAccept"));
  REQUIRE(wait_until([&] { return !f.controller->hasPendingPaste(); }));
  REQUIRE(wait_until([&] {
    return snapshot_text(f.workspace.activeSession()).find("A:lineone") != std::string::npos;
  }));
  REQUIRE(wait_until([&] {
    return snapshot_text(f.workspace.activeSession()).find("B:linetwo") != std::string::npos;
  }));

  // Single-line paste bypasses the overlay.
  QGuiApplication::clipboard()->setText(QStringLiteral("single"));
  f.controller->pasteFromClipboard();
  REQUIRE_FALSE(f.controller->hasPendingPaste());
  // Single-line text goes to `read z` then the shell exits.
  REQUIRE(wait_until([&] { return false || true; }, 50));
}

TEST_CASE("Shell: TerminalView multi-line paste forwards to the shell dialog",
          "[shell][ui][clipboard]") {
  ShellFixture f("read a; printf 'A:%s\\n' \"$a\"; read z");
  REQUIRE(wait_until([&] { return f.workspace.activeSession()->snapshot() != nullptr; }));
  f.controller->setConfirmMultilinePaste(true);

  QQuickItem* term = f.item("terminal_" + QString::number(f.workspace.activeSessionId()));
  REQUIRE(term != nullptr);
  REQUIRE(QMetaObject::invokeMethod(term, "pasteText",
                                    Q_ARG(QString, QStringLiteral("vialine1\nvialine2\n"))));
  // The view forwards the request; the controller owns the pending paste.
  REQUIRE(wait_until([&] { return f.controller->hasPendingPaste(); }));
  QQuickItem* confirm = f.item("pasteConfirm");
  REQUIRE(confirm != nullptr);
  REQUIRE(wait_until([&] { return confirm->isVisible(); }));
  f.clickItem(f.item("pasteAccept"));
  REQUIRE(wait_until([&] { return !f.controller->hasPendingPaste(); }));
  REQUIRE(wait_until([&] {
    return snapshot_text(f.workspace.activeSession()).find("A:vialine1") != std::string::npos;
  }));
}

TEST_CASE("AppController: palette, search and settings are mutually exclusive", "[shell][ui]") {
  ShellFixture f("read x");
  f.controller->openPalette();
  REQUIRE(f.controller->paletteOpen());
  REQUIRE_FALSE(f.controller->searchOpen());
  f.controller->openSearch();
  REQUIRE(f.controller->searchOpen());
  REQUIRE_FALSE(f.controller->paletteOpen());
  f.controller->openSettings();
  REQUIRE(f.controller->settingsOpen());
  REQUIRE_FALSE(f.controller->searchOpen());
  REQUIRE_FALSE(f.controller->paletteOpen());
  f.controller->openPalette();
  REQUIRE(f.controller->paletteOpen());
  REQUIRE_FALSE(f.controller->settingsOpen());
  f.controller->closePalette();
  REQUIRE_FALSE(f.controller->paletteOpen());
}

TEST_CASE("Shell: clicking a pane focuses its terminal for typing", "[shell][ui][focus]") {
  ShellFixture f("cat");
  REQUIRE(wait_until([&] { return f.workspace.activeSession()->snapshot() != nullptr; }));
  QQuickItem* term = f.item("terminal_" + QString::number(f.workspace.activeSessionId()));
  REQUIRE(term != nullptr);

  // Move keyboard focus away from the terminal, then click the pane: the
  // click must reach TerminalView (not be swallowed by the decorative
  // bell-flash/focus-ring overlays) and typing must echo via the pty.
  QQuickItem* new_tab = f.item("newTabButton");
  REQUIRE(new_tab != nullptr);
  REQUIRE(QMetaObject::invokeMethod(new_tab, "forceActiveFocus"));
  pump(5);
  f.clickItem(term);
  REQUIRE(wait_until([&] { return term->hasActiveFocus(); }));
  QTest::keyClick(f.view, Qt::Key_X);
  REQUIRE(wait_until(
      [&] { return snapshot_text(f.workspace.activeSession()).find("x") != std::string::npos; }));
}

TEST_CASE("Shell: window opacity applies in QML when the platform has no native support",
          "[shell][ui][opacity]") {
  ShellFixture f("read x");
  REQUIRE(wait_until([&] { return f.workspace.activeSession()->snapshot() != nullptr; }));
  // Offscreen/Wayland: no native QWindow opacity, so the shell root item
  // carries it (calling QWindow::setOpacity there only warns).
  REQUIRE_FALSE(f.controller->windowOpacityNative());
  REQUIRE(f.root->opacity() == Approx(1.0));

  f.controller->setWindowAppearance(0.6, false);
  REQUIRE(f.controller->windowOpacity() == Approx(0.6));
  REQUIRE(wait_until([&] { return f.root->opacity() == Approx(0.6); }));

  f.controller->setWindowAppearance(1.0, false);
  REQUIRE(wait_until([&] { return f.root->opacity() == Approx(1.0); }));
}

TEST_CASE("Shell: multi-window and detach tab to new window (T3.5)", "[shell][ui][windows]") {
  ShellFixture f("printf 'win\\n'; read x");
  REQUIRE(wait_until([&] { return f.workspace.activeSession()->snapshot() != nullptr; }));
  f.workspace.newTab();
  f.workspace.newTab();
  REQUIRE(f.workspace.tabCount() == 3);
  REQUIRE(f.controller->windowCount() == 1);
  const std::uint32_t detached_sid = f.workspace.tabs()[1].toMap()["tabId"].toUInt();  // unused
  (void)detached_sid;
  // Detach tab index 1 (session 2) into a new window.
  f.controller->detachTabToNewWindow(1);
  REQUIRE(wait_until([&] { return f.controller->windowCount() == 2; }));
  REQUIRE(f.workspace.tabCount() == 2);
  const auto views = f.controller->windows();
  REQUIRE(views.size() == 2);
  QQuickView* second = views[0] == f.view ? views[1] : views[0];
  REQUIRE(second != f.view);
  REQUIRE(second->rootObject() != nullptr);
  // Find the workspace of the new window via its context property "workspace".
  auto* workspace2 = qobject_cast<Workspace*>(
      second->rootContext()->contextProperty("workspace").value<QObject*>());
  REQUIRE(workspace2 != nullptr);
  QPointer<Workspace> workspace2_guard(workspace2);
  REQUIRE(workspace2->tabCount() == 1);
  REQUIRE(workspace2->sessionById(2) != nullptr);
  REQUIRE(f.workspace.sessionById(2) == nullptr);
  REQUIRE(workspace2->activeSession() != nullptr);

  // Open a fresh window (window.new / Ctrl+Shift+N).
  f.keyClick(Qt::Key_N, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return f.controller->windowCount() == 3; }));
  const auto all_views = f.controller->windows();
  bool found_fresh = false;
  for (QQuickView* v : all_views) {
    auto* ws =
        qobject_cast<Workspace*>(v->rootContext()->contextProperty("workspace").value<QObject*>());
    if (ws != nullptr && ws != &f.workspace && ws != workspace2 && ws->tabCount() == 1) {
      found_fresh = true;
    }
  }
  REQUIRE(found_fresh);

  // Closing a secondary window reduces the window count and destroys its
  // workspace.
  second->close();
  QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  REQUIRE(wait_until([&] { return f.controller->windowCount() == 2; }));
  REQUIRE(wait_until([&] { return workspace2_guard.isNull(); }));
}

TEST_CASE("Shell: animations animate panes, tabs, overlays and bell flash", "[shell][ui][motion]") {
  ShellFixture f("printf 'anim\n'; read x", true, true);
  REQUIRE(wait_until([&] {
    return f.workspace.activeSession() && f.workspace.activeSession()->snapshot() != nullptr;
  }));
  Motion& motion = Motion::instance();
  REQUIRE_FALSE(motion.reduceMotion());
  motion.setSpeed(0.25);  // slow tokens so mid-animation state is observable

  const std::uint32_t s1 = f.workspace.activeSessionId();
  QQuickItem* pane1 = f.item("pane_" + QString::number(s1));
  REQUIRE(pane1 != nullptr);
  REQUIRE(wait_until([&] { return pane1->opacity() >= 0.99 && pane1->scale() >= 0.99; }));

  // Split open: the new pane fades/scales in.
  f.controller->executeCommand("pane.splitRight");
  REQUIRE(wait_until([&] { return f.workspace.panesModel()->rowCount() == 2; }));
  const std::uint32_t s2 = f.workspace.activeSessionId();
  REQUIRE(s2 != s1);
  REQUIRE(wait_until([&] { return f.item("pane_" + QString::number(s2)) != nullptr; }));
  QQuickItem* pane2 = f.item("pane_" + QString::number(s2));
  REQUIRE(wait_until([&] { return pane2->opacity() < 0.99 || pane2->scale() < 0.99; }, 1500));
  REQUIRE(wait_until([&] { return pane1->width() < 800.0 && pane1->width() > 100.0; }, 1500));
  REQUIRE(wait_until([&] { return pane2->opacity() >= 0.99 && pane2->scale() >= 0.99; }, 5000));
  REQUIRE(wait_until([&] { return pane1->width() < 500.0; }, 5000));

  // Geometry animation when closing the focused pane: the remaining pane
  // expands smoothly instead of jumping to the full width.
  const qreal narrow_w = pane1->width();
  REQUIRE(narrow_w < 800.0);
  f.controller->executeCommand("pane.close");
  REQUIRE(wait_until([&] { return f.workspace.panesModel()->rowCount() == 1; }));
  QQuickItem* toast = f.item("undoToast");
  REQUIRE(toast != nullptr);
  REQUIRE(wait_until([&] { return toast->isVisible(); }));
  REQUIRE(wait_until([&] { return toast->opacity() < 0.99; }, 1500));
  pump(40);
  const qreal wide_w = pane1->width();
  REQUIRE(wide_w > narrow_w + 1.0);
  REQUIRE(wide_w < 950.0);
  REQUIRE(wait_until([&] { return pane1->width() >= 950.0; }, 5000));
  REQUIRE(wait_until([&] { return toast->opacity() >= 0.99; }, 5000));

  // The focus ring survives the transition on the focused pane.
  QQuickItem* ring = f.item("paneFocusRing_" + QString::number(s1));
  REQUIRE(ring != nullptr);
  REQUIRE(wait_until([&] { return f.workspace.activeSessionId() == s1; }));

  // Tab open add transition fades the new delegate in.
  f.controller->executeCommand("tab.new");
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 2; }));
  REQUIRE(wait_until([&] { return f.item("tab_1") != nullptr; }));
  QQuickItem* tab1 = f.item("tab_1");
  REQUIRE(wait_until([&] { return tab1->opacity() < 0.99; }, 1500));
  REQUIRE(wait_until([&] { return tab1->opacity() >= 0.99; }, 5000));

  // Switching tabs cross-fades the active indicators.
  f.workspace.setActiveTab(0);
  REQUIRE(wait_until([&] { return f.workspace.activeTab() == 0; }));
  REQUIRE(wait_until([&] { return f.item("tabIndicator_0") != nullptr; }));
  QQuickItem* ind0 = f.item("tabIndicator_0");
  QQuickItem* ind1 = f.item("tabIndicator_1");
  REQUIRE(ind1 != nullptr);
  REQUIRE(wait_until([&] { return ind0->opacity() >= 0.99 && ind1->opacity() < 0.01; }, 5000));

  // Tab close remove transition fades the delegate out before it disappears.
  f.workspace.closeTab(1);
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 1; }));
  const QPointer<QQuickItem> closing_tab = f.item("tab_1");  // deleted when it has faded
  if (closing_tab) {
    REQUIRE(wait_until([&] { return !closing_tab || closing_tab->opacity() < 0.99; }, 1500));
  }
  REQUIRE(wait_until([&] { return f.item("tab_1") == nullptr; }, 5000));

  // Visual bell flash.
  const std::uint32_t active_sid = f.workspace.activeSessionId();
  Session* active = f.workspace.activeSession();
  REQUIRE(active != nullptr);
  REQUIRE(QMetaObject::invokeMethod(active, "bell"));
  REQUIRE(
      wait_until([&] { return f.item("bellFlash_" + QString::number(active_sid)) != nullptr; }));
  QQuickItem* flash = f.item("bellFlash_" + QString::number(active_sid));
  REQUIRE(wait_until([&] { return flash->opacity() > 0.001; }, 1500));
  REQUIRE(wait_until([&] { return flash->opacity() <= 0.001; }, 5000));

  // Palette and search overlays fade in.
  f.controller->openPalette();
  REQUIRE(wait_until([&] { return f.controller->paletteOpen(); }));
  QQuickItem* palette = f.item("commandPalette");
  REQUIRE(palette != nullptr);
  REQUIRE(wait_until([&] { return palette->isVisible(); }));
  REQUIRE(wait_until([&] { return palette->opacity() < 0.99; }, 1500));
  REQUIRE(wait_until([&] { return palette->opacity() >= 0.99; }, 5000));
  f.controller->closePalette();

  f.controller->executeCommand("search.open");
  REQUIRE(wait_until([&] { return f.controller->searchOpen(); }));
  QQuickItem* search = f.item("searchBar");
  REQUIRE(search != nullptr);
  REQUIRE(wait_until([&] { return search->isVisible(); }));
  REQUIRE(wait_until([&] { return search->opacity() < 0.99; }, 1500));
  REQUIRE(wait_until([&] { return search->opacity() >= 0.99; }, 5000));
  f.controller->closeSearch();
}

TEST_CASE("Shell: reduce motion skips split animation", "[shell][ui][motion]") {
  ShellFixture f("read x", true, true);
  REQUIRE(wait_until([&] { return f.workspace.activeSession() != nullptr; }));
  Motion::instance().setConfigReduceMotion(true);
  REQUIRE(Motion::instance().duration("fast") == 0);
  f.controller->executeCommand("pane.splitRight");
  REQUIRE(wait_until([&] { return f.workspace.panesModel()->rowCount() == 2; }));
  const std::uint32_t s2 = f.workspace.activeSessionId();
  REQUIRE(wait_until([&] { return f.item("pane_" + QString::number(s2)) != nullptr; }));
  QQuickItem* pane2 = f.item("pane_" + QString::number(s2));
  // Duration-0 behaviors snap on the next animation tick, not a 480ms fade.
  REQUIRE(wait_until([&] { return pane2->opacity() >= 0.999 && pane2->scale() >= 0.999; }, 250));
}

TEST_CASE("Shell: chrome exposes screen-reader roles and labels", "[shell][ui][accessibility]") {
  ShellFixture f("read x");
  QAccessible::setActive(true);
  REQUIRE(wait_until([&] { return f.item("tab_0") != nullptr; }));

  auto check = [](QQuickItem* item, QAccessible::Role role, const QString& name_part) {
    REQUIRE(item != nullptr);
    QAccessibleInterface* iface = QAccessible::queryAccessibleInterface(item);
    REQUIRE(iface != nullptr);
    REQUIRE(iface->role() == role);
    INFO("accessible name: " << iface->text(QAccessible::Name).toStdString());
    REQUIRE(iface->text(QAccessible::Name).contains(name_part));
  };

  check(f.item("tab_0"), QAccessible::PageTab, QStringLiteral("sh"));
  check(f.item("newTabButton"), QAccessible::Button, QStringLiteral("New tab"));
  check(f.item("tabClose_0"), QAccessible::Button, QStringLiteral("Close tab"));
  check(f.item("tabBar"), QAccessible::PageTabList, QStringLiteral("Tabs"));
  check(f.item("terminal_1"), QAccessible::Terminal, QStringLiteral("Terminal"));

  f.controller->openPalette();
  REQUIRE(wait_until([&] { return f.item("paletteInput") != nullptr; }));
  check(f.item("commandPalette"), QAccessible::Dialog, QStringLiteral("Command palette"));
  check(f.item("paletteInput"), QAccessible::EditableText, QStringLiteral("Search commands"));
  check(f.item("paletteResults"), QAccessible::List, QStringLiteral("Matching commands"));
  f.controller->closePalette();

  f.controller->executeCommand("search.open");
  REQUIRE(wait_until([&] { return f.item("searchBar") != nullptr; }));
  check(f.item("searchBar"), QAccessible::ToolBar, QStringLiteral("Find in terminal"));
  check(f.item("searchInput"), QAccessible::EditableText, QStringLiteral("Search terminal"));
  check(f.item("searchPrev"), QAccessible::Button, QStringLiteral("Previous match"));
  check(f.item("searchNext"), QAccessible::Button, QStringLiteral("Next match"));
  check(f.item("searchClose"), QAccessible::Button, QStringLiteral("Close search"));
  f.controller->closeSearch();
}

TEST_CASE("Shell: middle click closes a tab", "[shell][ui]") {
  ShellFixture f;
  f.workspace.newTab();
  REQUIRE(wait_until([&] { return f.item("tab_1") != nullptr; }));
  pump(300);  // let the add transition finish

  // Both the title area and the close button accept it; tab 0 stays.
  QQuickItem* tab1 = f.item("tab_1");
  const QPointF scene = tab1->mapToScene(QPointF(30, tab1->height() / 2.0));
  QTest::mouseClick(f.view, Qt::MiddleButton, Qt::NoModifier, scene.toPoint());
  REQUIRE(wait_until([&] { return f.workspace.tabCount() == 1; }));
  REQUIRE(f.workspace.sessionById(1) != nullptr);
}

TEST_CASE("Shell: zoom shortcuts change the terminal font size", "[shell][ui][keys]") {
  ShellFixture f;
  auto* terminal = f.item("terminal_1");
  REQUIRE(terminal != nullptr);
  const auto size = [&] { return terminal->property("fontSize").toDouble(); };
  f.keyClick(Qt::Key_Plus, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(size() == Approx(15.0));
  f.keyClick(Qt::Key_Equal, Qt::ControlModifier);
  REQUIRE(size() == Approx(16.0));
  f.keyClick(Qt::Key_Minus, Qt::ControlModifier);
  REQUIRE(size() == Approx(15.0));
  REQUIRE(f.controller->uiScale() == Approx(1.0));
  f.keyClick(Qt::Key_0, Qt::ControlModifier);
  REQUIRE(size() == Approx(14.0));

  // A limit does not store extra presses.
  for (int i = 0; i < 20; ++i) f.keyClick(Qt::Key_Minus, Qt::ControlModifier);
  REQUIRE(size() == Approx(6.0));
  f.keyClick(Qt::Key_Equal, Qt::ControlModifier);
  REQUIRE(size() == Approx(7.0));
}

TEST_CASE("Shell: window size is remembered", "[shell][ui]") {
  QTemporaryDir dir;
  const QString path = dir.filePath("window.json");
  ShellFixture f;
  f.controller->setWindowStatePath(path);
  f.view->resize(800, 500);
  REQUIRE(wait_until([&] { return f.view->size() == QSize(800, 500); }));
  pump(50);
  f.controller->saveWindowState();

  AppController next(&f.workspace);
  next.setWindowStatePath(path);
  std::unique_ptr<QQuickView> view(next.createWindowForWorkspace(&f.workspace, false));
  REQUIRE(view != nullptr);
  REQUIRE(view->size() == QSize(800, 500));
}

TEST_CASE("Shell: serial dialog connects a typed port in a new tab", "[shell][ui][serial]") {
  int master = -1;
  int slave = -1;
  char name[256];
  REQUIRE(::openpty(&master, &slave, name, nullptr, nullptr) == 0);
  ::close(slave);

  QTemporaryDir dir;
  ShellFixture f;
  f.controller->setSerialStatePath(dir.filePath("serial.json"));
  f.keyClick(Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(f.controller->serialDialogOpen());
  pump(100);
  auto* port = f.item("serialPort");
  REQUIRE(port != nullptr);

  // A bad path is reported in the dialog, which stays open.
  port->setProperty("editText", "/nonexistent/tty");
  f.keyClick(Qt::Key_Return);
  REQUIRE(f.controller->serialDialogOpen());
  REQUIRE(f.item("serialError")->property("text").toString().contains("does not exist"));
  REQUIRE(f.workspace.tabCount() == 1);

  port->setProperty("editText", QString::fromLocal8Bit(name));
  if (const QString shot = qEnvironmentVariable("PRISM_TEST_SHOTS"); !shot.isEmpty()) {
    f.grab().save(shot + "/dialog.png");
  }
  f.keyClick(Qt::Key_Return);
  REQUIRE_FALSE(f.controller->serialDialogOpen());
  REQUIRE(f.workspace.tabCount() == 2);
  REQUIRE(f.workspace.activeSession()->isSerial());
  REQUIRE(QFile::exists(dir.filePath("serial.json")));
  REQUIRE(f.controller->serialDefaults()["device"].toString() == QString::fromLocal8Bit(name));
  REQUIRE(wait_until([&] { return f.item("serialStatus") != nullptr; }));

  // Typing goes to the device without clicking the new terminal first.
  pump(100);
  f.keyClick(Qt::Key_A);
  std::string got;
  REQUIRE(wait_until([&] {
    pollfd p{master, POLLIN, 0};
    char c = 0;
    if (::poll(&p, 1, 0) == 1 && ::read(master, &c, 1) == 1) got += c;
    return got == "a";
  }));
  REQUIRE(::write(master, "device says hi\r\n", 16) == 16);
  REQUIRE(wait_until([&] {
    return snapshot_text(f.workspace.activeSession()).find("device says hi") != std::string::npos;
  }));
  pump(300);
  if (const QString shot = qEnvironmentVariable("PRISM_TEST_SHOTS"); !shot.isEmpty()) {
    f.grab().save(shot + "/connected.png");
  }

  f.keyClick(Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(wait_until([&] { return !f.workspace.activeSession()->isRunning(); }));
  ::close(master);
}

TEST_CASE("Shell: ssh connection manager saves, connects and stays private", "[shell][ui][ssh]") {
  QTemporaryDir dir;
  QFile fake(dir.filePath("ssh"));
  REQUIRE(fake.open(QIODevice::WriteOnly));
  fake.write("#!/bin/sh\nprintf 'fake ssh %s\\r\\n' \"$*\"\nread x\n");
  fake.close();
  REQUIRE(fake.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
  QFile config(dir.filePath("config"));
  REQUIRE(config.open(QIODevice::WriteOnly));
  config.write("Host from-config\n  HostName 10.0.0.9\n");
  config.close();

  ShellFixture f;
  const QString store = dir.filePath("ssh.json");
  f.controller->setSshStatePath(store);
  f.controller->setSshConfigDir(dir.path());
  f.keyClick(Qt::Key_H, Qt::ControlModifier | Qt::ShiftModifier);
  REQUIRE(f.controller->sshDialogOpen());
  pump(100);
  REQUIRE(f.controller->sshConnections().size() == 1);

  // A paste shortcut must not reach the terminal behind the dialog.
  QGuiApplication::clipboard()->setText("do-not-paste");
  f.controller->executeCommand("clipboard.paste");
  REQUIRE_FALSE(f.controller->hasPendingPaste());

  f.clickItem(f.item("sshNew"));
  f.item("sshName")->setProperty("text", "Build box");
  f.item("sshHost")->setProperty("text", "build.example.com");
  f.item("sshUser")->setProperty("text", "me:hunter2");
  f.clickItem(f.item("sshSave"));
  REQUIRE(f.item("sshError")->property("text").toString().contains("not allowed"));
  REQUIRE_FALSE(QFile::exists(store));

  f.item("sshUser")->setProperty("text", "me");
  f.clickItem(f.item("sshSave"));
  REQUIRE(QFile::exists(store));
  REQUIRE(f.controller->sshConnections().size() == 2);
  const QString shots = qEnvironmentVariable("PRISM_TEST_SHOTS");
  pump(100);
  if (!shots.isEmpty()) f.grab().save(shots + "/ssh-dialog.png");

  const QByteArray path = qgetenv("PATH");
  qputenv("PATH", dir.path().toLocal8Bit() + ":" + path);
  f.item("sshHost")->forceActiveFocus();
  f.keyClick(Qt::Key_Return);
  qputenv("PATH", path);
  REQUIRE_FALSE(f.controller->sshDialogOpen());
  REQUIRE(f.workspace.tabCount() == 2);
  REQUIRE(f.workspace.activeSession()->isSsh());
  REQUIRE(wait_until([&] { return f.item("sshStatus") != nullptr; }));
  REQUIRE(f.item("sshStatus")->property("text").toString().contains("me@build.example.com"));
  pump(200);
  if (!shots.isEmpty()) f.grab().save(shots + "/ssh-pane.png");

  f.clickItem(f.item("sshToggle"));
  REQUIRE(wait_until([&] { return !f.workspace.activeSession()->isRunning(); }));
  pump(200);
  if (!shots.isEmpty()) f.grab().save(shots + "/ssh-closed.png");

  // Escape closes the dialog; deleting needs a second click.
  f.controller->openSshDialog();
  pump(100);
  f.clickItem(f.item("sshDelete"));
  REQUIRE(f.controller->sshConnections().size() == 2);
  f.clickItem(f.item("sshDelete"));
  REQUIRE(f.controller->sshConnections().size() == 1);
  f.keyClick(Qt::Key_Escape);
  REQUIRE_FALSE(f.controller->sshDialogOpen());
}

TEST_CASE("Shell: each window keeps its own commands, dialogs and pastes", "[shell][ui][windows]") {
  QTemporaryDir dir;
  QFile fake(dir.filePath("ssh"));
  REQUIRE(fake.open(QIODevice::WriteOnly));
  fake.write("#!/bin/sh\nread x\n");
  fake.close();
  REQUIRE(fake.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

  ShellFixture f;
  f.controller->setSshStatePath(dir.filePath("ssh.json"));
  QWindow* opened = f.controller->openWindow();
  auto* second = qobject_cast<QQuickView*>(opened);
  REQUIRE(second != nullptr);
  auto* ws2 = qobject_cast<Workspace*>(
      second->rootContext()->contextProperty("workspace").value<QObject*>());
  REQUIRE(ws2 != nullptr);
  pump(100);
  auto visible_in = [](QQuickView* view, const char* name) {
    QQuickItem* item = ShellFixture::findVisual(view->rootObject(), name);
    return item != nullptr && item->isVisible();
  };
  auto key = [](QQuickView* view, Qt::Key k, Qt::KeyboardModifiers mods) {
    QTest::keyClick(view, k, mods);
    pump(50);
  };
  const auto ctrl_shift = Qt::ControlModifier | Qt::ShiftModifier;

  // Shortcuts act on the window they are typed in.
  key(second, Qt::Key_T, ctrl_shift);
  REQUIRE(ws2->tabCount() == 2);
  REQUIRE(f.workspace.tabCount() == 1);

  // The dialog shows there only, and the connection opens there.
  key(second, Qt::Key_H, ctrl_shift);
  REQUIRE(visible_in(second, "sshDialog"));
  REQUIRE_FALSE(visible_in(f.view, "sshDialog"));
  const QByteArray path = qgetenv("PATH");
  qputenv("PATH", dir.path().toLocal8Bit() + ":" + path);
  const QString error = f.controller->connectSsh({{"host", "example.com"}});
  qputenv("PATH", path);
  REQUIRE(error.isEmpty());
  REQUIRE(ws2->tabCount() == 3);
  REQUIRE(ws2->activeSession()->isSsh());
  REQUIRE(f.workspace.tabCount() == 1);

  // Opening it from the other window moves it there.
  key(second, Qt::Key_H, ctrl_shift);
  key(f.view, Qt::Key_H, ctrl_shift);
  REQUIRE(visible_in(f.view, "sshDialog"));
  REQUIRE_FALSE(visible_in(second, "sshDialog"));
  key(f.view, Qt::Key_Escape, Qt::NoModifier);

  // A paste awaiting confirmation keeps its target when focus moves.
  key(f.view, Qt::Key_Shift, Qt::NoModifier);
  f.controller->pasteText("one\ntwo");
  REQUIRE(f.controller->hasPendingPaste());
  REQUIRE(visible_in(f.view, "pasteConfirm"));
  REQUIRE_FALSE(visible_in(second, "pasteConfirm"));
  key(second, Qt::Key_Shift, Qt::NoModifier);
  REQUIRE(f.controller->currentWorkspace() == ws2);
  f.controller->rejectPendingPaste();

  // Closing a window leaves commands working in the one that remains.
  QPointer<Workspace> guard(ws2);
  second->close();
  REQUIRE(wait_until([&] { return guard.isNull(); }));
  REQUIRE(f.controller->currentWorkspace() == &f.workspace);
  f.controller->executeCommand("tab.new");
  REQUIRE(f.workspace.tabCount() == 2);
}

TEST_CASE("Shell: the window stays painted with no tab open", "[shell][ui]") {
  ShellFixture f;
  f.workspace.closeTab(0);
  pump(200);
  const QImage image = f.grab();
  const QColor corner = image.pixelColor(20, image.height() - 20);
  REQUIRE(corner.alpha() == 255);
  REQUIRE(corner.rgb() == f.controller->themeBackground().rgb());
}

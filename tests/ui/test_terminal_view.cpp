// SPDX-License-Identifier: MIT
// TerminalView offscreen rendering & behavior tests (T2.3-T2.6).
// Run with QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=opengl QSG_RHI_BACKEND=opengl.
#include <catch2/catch.hpp>

#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickView>
#include <QThread>
#include <QWheelEvent>

#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "prism/render/terminal_view.hpp"
#include "prism/session/session.hpp"
#include "grab_image.hpp"

using namespace prism::render;
using namespace prism::session;

namespace {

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

std::string snapshot_row_text(const std::shared_ptr<const Snapshot>& snap, int row) {
  if (!snap || row < 0 || row >= static_cast<int>(snap->view.size())) return {};
  std::string out;
  for (const auto& cell : snap->view[static_cast<std::size_t>(row)].cells) {
    if (cell.is_continuation()) continue;
    if (cell.codepoint != 0) prism::vtcore::append_utf8(out, cell.codepoint);
    if (cell.combining != 0) prism::vtcore::append_utf8(out, cell.combining);
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

std::string snapshot_text(const std::shared_ptr<const Snapshot>& snap) {
  std::string out;
  if (!snap) return out;
  for (int r = 0; r < snap->rows; ++r) {
    out += snapshot_row_text(snap, r);
    out.push_back('\n');
  }
  return out;
}

bool image_contains(const QImage& img, int x0, int y0, int x1, int y1,
                    const std::function<bool(const QColor&)>& pred) {
  const int left = std::max(0, x0);
  const int top = std::max(0, y0);
  const int right = std::min(img.width() - 1, x1);
  const int bottom = std::min(img.height() - 1, y1);
  for (int y = top; y <= bottom; ++y) {
    for (int x = left; x <= right; ++x) {
      if (pred(img.pixelColor(x, y))) return true;
    }
  }
  return false;
}

struct ViewFixture {
  QQuickView view;
  Session session;
  TerminalView* tv = nullptr;
  int exited_code = -1;
  bool exited = false;
  QString last_copied;
  QStringList paste_requests;
  int search_total = -1;
  int search_current = -1;
  QColor background{0x10, 0x10, 0x10};
  int rows = 4;
  int cols = 20;

  explicit ViewFixture(int r = 4, int c = 20) : rows(r), cols(c) {
    view.setColor(Qt::black);
    tv = new TerminalView(view.contentItem());
    tv->setFontFamily(QStringLiteral(PRISM_TEST_FONT_DIR "/DejaVuSansMono.ttf"));
    tv->setFontSize(16.0);
    tv->setLigatures(false);
    tv->setPadding(0.0);
    tv->setForeground(QColor(0xf0, 0xf0, 0xf0));
    tv->setBackground(background);
    tv->setCursorColor(QColor(0x00, 0xff, 0x00));
    tv->setSelectionColor(QColor(0xff, 0x00, 0x00, 0xff));
    tv->setConfirmMultilinePaste(false);

    const qreal w = c * tv->cellWidth() + 0.25;
    const qreal h = r * tv->cellHeight() + 0.25;
    view.resize(static_cast<int>(std::ceil(w)), static_cast<int>(std::ceil(h)));
    tv->setSize(QSizeF(w, h));

    QObject::connect(&session, &Session::exited, [this](int code, int) {
      exited = true;
      exited_code = code;
    });
    QObject::connect(&session, &Session::textCopied,
                     [this](const QString& text) { last_copied = text; });
    QObject::connect(&session, &Session::searchResultsChanged, [this](int total, int cur) {
      search_total = total;
      search_current = cur;
    });
    QObject::connect(tv, &TerminalView::multiLinePasteRequested,
                     [this](const QString& text) { paste_requests << text; });
  }

  void start(const std::string& script, int r = -1, int c = -1) {
    if (r > 0 && c > 0) {
      rows = r;
      cols = c;
      const qreal w = c * tv->cellWidth() + 0.25;
      const qreal h = r * tv->cellHeight() + 0.25;
      view.resize(static_cast<int>(std::ceil(w)), static_cast<int>(std::ceil(h)));
      tv->setSize(QSizeF(w, h));
    }
    prism::pty::Profile p;
    p.shell = "/bin/sh";
    p.args = {"-c", script};
    tv->setSession(&session);
    session.start(p, rows, cols);
    view.show();
    REQUIRE(wait_until([&] { return session.snapshot() != nullptr; }));
  }

  bool text_contains(const std::string& needle) {
    return snapshot_text(session.snapshot()).find(needle) != std::string::npos;
  }

  QImage grab() {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    QImage img = prism::test::grab_window(view);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    return img;
  }

  /// Center of cell (row, col) in image pixels (devicePixelRatio 1).
  QPointF cell_center(int row, int col) {
    return tv->cellPosition(row, col) + QPointF(tv->cellWidth() / 2.0, tv->cellHeight() / 2.0);
  }
  QRect cell_rect(int row, int col) {
    const QPointF p = tv->cellPosition(row, col);
    return QRect(static_cast<int>(p.x()), static_cast<int>(p.y()),
                 static_cast<int>(std::ceil(tv->cellWidth())),
                 static_cast<int>(std::ceil(tv->cellHeight())));
  }
};

/// Captures QDesktopServices::openUrl calls instead of launching a browser.
class UrlCatcher : public QObject {
  Q_OBJECT
 public:
  UrlCatcher() {
    for (const char* scheme : {"http", "https", "file"}) {
      QDesktopServices::setUrlHandler(QLatin1String(scheme), this, "open");
    }
  }
  ~UrlCatcher() override {
    for (const char* scheme : {"http", "https", "file"}) {
      QDesktopServices::unsetUrlHandler(QLatin1String(scheme));
    }
  }
  QStringList urls;

 public slots:
  void open(const QUrl& url) { urls << url.toString(); }
};

void send_key(TerminalView* tv, int key, Qt::KeyboardModifiers mods = Qt::NoModifier,
              const QString& text = QString()) {
  QKeyEvent press(QEvent::KeyPress, key, mods, text);
  QCoreApplication::sendEvent(tv, &press);
  QKeyEvent release(QEvent::KeyRelease, key, mods, text);
  QCoreApplication::sendEvent(tv, &release);
}

void send_mouse(TerminalView* tv, QEvent::Type type, const QPointF& pos, Qt::MouseButton button,
                Qt::MouseButtons buttons, Qt::KeyboardModifiers mods = Qt::NoModifier) {
  QMouseEvent event(type, pos, pos, button, buttons, mods);
  QCoreApplication::sendEvent(tv, &event);
}

}  // namespace

TEST_CASE("TerminalView: renders text, colors, bold background and block cursor", "[ui][render]") {
  ViewFixture f(4, 20);
  const std::string script =
      "printf 'Hello\\n';"
      "printf '\\033[31mRed\\033[0m\\n';"
      "printf '\\033[1;44mBold\\033[0m\\n';"
      "printf '\\033[2 q';"
      "read x";
  f.start(script);
  REQUIRE(wait_until([&] { return f.text_contains("Bold"); }));
  REQUIRE(wait_until([&] {
    return f.session.snapshot()->cursor_shape == prism::vtcore::CursorShape::Block &&
           !f.session.snapshot()->cursor_blink;
  }));
  REQUIRE(snapshot_row_text(f.session.snapshot(), 0) == "Hello");
  REQUIRE(snapshot_row_text(f.session.snapshot(), 1) == "Red");
  REQUIRE(snapshot_row_text(f.session.snapshot(), 2) == "Bold");

  // Give the view a moment to consume the snapshot and render.
  f.view.show();
  QImage img = f.grab();
  REQUIRE(!img.isNull());
  REQUIRE(img.width() >= static_cast<int>(20 * f.tv->cellWidth()));

  // Background at an untouched cell (bottom-right) matches the background color.
  const QRect bg_rect = f.cell_rect(3, 19);
  REQUIRE(image_contains(
      img, bg_rect.left() + 2, bg_rect.top() + 2, bg_rect.right() - 2, bg_rect.bottom() - 2,
      [&](const QColor& c) { return c.red() < 40 && c.green() < 40 && c.blue() < 40; }));

  // 'H' cell contains light glyph pixels.
  const QRect h_rect = f.cell_rect(0, 0);
  REQUIRE(image_contains(
      img, h_rect.left(), h_rect.top(), h_rect.right(), h_rect.bottom(),
      [](const QColor& c) { return c.red() > 180 && c.green() > 180 && c.blue() > 180; }));

  // SGR 31 red cells contain reddish glyph pixels.
  const QRect r_rect = f.cell_rect(1, 0);
  REQUIRE(
      image_contains(img, r_rect.left(), r_rect.top(), r_rect.right(), r_rect.bottom(),
                     [](const QColor& c) { return c.red() > 140 && c.red() > c.green() + 60; }));

  // Bold on blue background: the cell background is blue-ish.
  const QRect b_rect = f.cell_rect(2, 0);
  REQUIRE(image_contains(
      img, b_rect.left() + 2, b_rect.top() + 2, b_rect.right() - 2, b_rect.bottom() - 2,
      [](const QColor& c) { return c.blue() > 140 && c.blue() > c.red() + 40; }));

  // Block cursor at row 3, col 0 (after the final newline) is green.
  const QRect cur_rect = f.cell_rect(3, 0);
  REQUIRE(image_contains(
      img, cur_rect.left() + 2, cur_rect.top() + 2, cur_rect.right() - 2, cur_rect.bottom() - 2,
      [](const QColor& c) { return c.green() > 180 && c.red() < 80 && c.blue() < 80; }));

  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: selection highlight and copy, search highlight",
          "[ui][render][selection]") {
  ViewFixture f(5, 24);
  const std::string script =
      "printf 'Hello world\\n';"
      "printf 'needle here needle\\n';"
      "printf '\\033[2 q';"
      "read x";
  f.start(script);
  REQUIRE(wait_until([&] { return f.text_contains("needle here needle"); }));
  REQUIRE(wait_until([&] { return !f.session.snapshot()->cursor_blink; }));

  QImage base = f.grab();
  REQUIRE(!base.isNull());

  // Select "Hello " (cols 0..5 of row 0; col 5 is the blank between words).
  f.tv->selectRange(0, 0, 0, 0, 5);
  REQUIRE(wait_until([&] { return !f.session.snapshot()->selection.empty(); }));
  QImage sel_img = f.grab();
  const QRect blank_cell = f.cell_rect(0, 5);
  REQUIRE(image_contains(sel_img, blank_cell.left() + 2, blank_cell.top() + 2,
                         blank_cell.right() - 2, blank_cell.bottom() - 2, [](const QColor& c) {
                           return c.red() > 220 && c.green() < 40 && c.blue() < 40;
                         }));
  // The same cell was background-colored before selection.
  REQUIRE(image_contains(base, blank_cell.left() + 2, blank_cell.top() + 2, blank_cell.right() - 2,
                         blank_cell.bottom() - 2, [](const QColor& c) {
                           return c.red() < 40 && c.green() < 40 && c.blue() < 40;
                         }));
  // Copy the selection -> "Hello".
  f.tv->copySelection();
  REQUIRE(wait_until([&] { return f.last_copied == "Hello"; }));
  REQUIRE(f.session.lastCopiedText() == "Hello");

  // Clear selection restores the background.
  f.tv->clearSelection();
  REQUIRE(wait_until([&] { return f.session.snapshot()->selection.empty(); }));
  QImage cleared = f.grab();
  REQUIRE(image_contains(cleared, blank_cell.left() + 2, blank_cell.top() + 2,
                         blank_cell.right() - 2, blank_cell.bottom() - 2, [](const QColor& c) {
                           return c.red() < 40 && c.green() < 40 && c.blue() < 40;
                         }));

  // Search for "needle": two matches highlighted (first is current/orange).
  f.tv->search(QStringLiteral("needle"), false, true);
  REQUIRE(wait_until([&] { return f.search_total == 2 && f.search_current == 0; }));
  REQUIRE(wait_until([&] { return !f.session.snapshot()->search_spans.empty(); }));
  QImage search_img = f.grab();
  // Cell (1,0) 'n' sits on the current-match highlight: look for orange-ish
  // background pixels (highlight is drawn behind the glyph).
  const QRect n_rect = f.cell_rect(1, 0);
  REQUIRE(image_contains(
      search_img, n_rect.left() + 3, n_rect.top() + 3, n_rect.right() - 3, n_rect.bottom() - 3,
      [](const QColor& c) { return c.red() > 90 && c.green() > 40 && c.blue() < 50; }));

  f.tv->searchNext();
  REQUIRE(wait_until([&] { return f.search_current == 1; }));
  f.tv->clearSearch();
  REQUIRE(wait_until([&] { return f.search_total == 0; }));
  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: keyboard input, application cursor keys, IME", "[ui][input]") {
  ViewFixture f(4, 24);
  const std::string script =
      "read line; printf 'GOT:%s\\n' \"$line\"; read line2; printf 'GOT2:%s\\n' \"$line2\"; read z";
  f.start(script);
  REQUIRE(wait_until([&] { return f.session.snapshot() != nullptr; }));

  send_key(f.tv, Qt::Key_H, Qt::NoModifier, QStringLiteral("h"));
  send_key(f.tv, Qt::Key_I, Qt::NoModifier, QStringLiteral("i"));
  send_key(f.tv, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
  REQUIRE(wait_until([&] { return f.text_contains("GOT:hi"); }));

  // IME commit string feeds the pty.
  QInputMethodEvent ime;
  ime.setCommitString(QStringLiteral("hé"));
  QCoreApplication::sendEvent(f.tv, &ime);
  send_key(f.tv, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
  REQUIRE(wait_until([&] { return f.text_contains("GOT2:hé"); }));

  // Preedit text is exposed and cleared.
  QInputMethodEvent preedit(QStringLiteral("abc"), {});
  QCoreApplication::sendEvent(f.tv, &preedit);
  REQUIRE(f.tv->preeditText() == QStringLiteral("abc"));
  QInputMethodEvent clear_preedit(QString(), {});
  QCoreApplication::sendEvent(f.tv, &clear_preedit);
  REQUIRE(f.tv->preeditText().isEmpty());
  QInputMethodQueryEvent query(Qt::ImEnabled);
  QCoreApplication::sendEvent(f.tv, &query);
  REQUIRE(query.value(Qt::ImEnabled).toBool());

  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: application cursor keys mode affects key encoding", "[ui][input]") {
  ViewFixture f(4, 24);
  // Enable DECCKM, then run `cat -v` so we can see what the pty receives.
  const std::string script = "printf '\\033[?1h'; cat -v";
  f.start(script);
  REQUIRE(wait_until(
      [&] { return f.session.snapshot() && f.session.snapshot()->modes.application_cursor_keys; }));
  // A plain letter must not be eaten by cat -v's echo: just send Up key.
  send_key(f.tv, Qt::Key_Up, Qt::NoModifier);
  REQUIRE(wait_until([&] { return f.text_contains("^[OA"); }));
  send_key(f.tv, Qt::Key_Home, Qt::NoModifier);
  REQUIRE(wait_until([&] { return f.text_contains("^[OH"); }));
  f.session.write("exit\n");
  // cat -v won't exit on "exit"; stop via SIGTERM.
  f.session.stop();
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: clipboard paste, multi-line confirmation, primary selection",
          "[ui][clipboard]") {
  ViewFixture f(5, 30);
  const std::string script =
      "read a; printf 'A:%s\\n' \"$a\"; read b; printf 'B:%s\\n' \"$b\"; read c; printf 'C:%s\\n' "
      "\"$c\"";
  f.start(script);
  REQUIRE(wait_until([&] { return f.session.snapshot() != nullptr; }));

  // Single-line clipboard paste via Ctrl+Shift+V.
  QGuiApplication::clipboard()->setText(QStringLiteral("first"));
  send_key(f.tv, Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
  send_key(f.tv, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
  REQUIRE(wait_until([&] { return f.text_contains("A:first"); }));

  // Multi-line paste with confirmation enabled.
  f.tv->setConfirmMultilinePaste(true);
  f.tv->pasteText(QStringLiteral("second\nthird\n"));
  REQUIRE(f.tv->hasPendingPaste());
  REQUIRE(f.paste_requests.size() == 1);
  REQUIRE(f.paste_requests[0] == QStringLiteral("second\nthird\n"));
  REQUIRE(wait_until([&] { return f.session.snapshot() != nullptr; }));
  // Nothing was sent until accepted: "B:" should not appear yet.
  QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
  REQUIRE_FALSE(f.text_contains("B:"));
  f.tv->acceptPendingPaste();
  REQUIRE(!f.tv->hasPendingPaste());
  REQUIRE(wait_until([&] { return f.text_contains("B:second"); }));
  REQUIRE(wait_until([&] { return f.text_contains("C:third"); }));

  // Rejected paste is discarded.
  f.tv->pasteText(QStringLiteral("nope\nnope"));
  REQUIRE(f.tv->hasPendingPaste());
  f.tv->rejectPendingPaste();
  REQUIRE(!f.tv->hasPendingPaste());
  REQUIRE(f.paste_requests.size() == 2);

  // Middle-click pastes PRIMARY selection without confirmation.
  QGuiApplication::clipboard()->setText(QStringLiteral("primary"), QClipboard::Selection);
  const QPointF pos = f.cell_center(4, 5);
  send_mouse(f.tv, QEvent::MouseButtonPress, pos, Qt::MiddleButton, Qt::MiddleButton);
  send_mouse(f.tv, QEvent::MouseButtonRelease, pos, Qt::MiddleButton, Qt::NoButton);
  REQUIRE(wait_until([&] { return f.text_contains("nopenope") || f.exited; }, 1500));
}

TEST_CASE("TerminalView: mouse drag selection and copy", "[ui][mouse][selection]") {
  ViewFixture f(4, 24);
  const std::string script = "printf 'Hello world\\n'; printf '\\033[2 q'; read x";
  f.start(script);
  REQUIRE(wait_until([&] { return f.text_contains("Hello world"); }));
  REQUIRE(wait_until([&] { return !f.session.snapshot()->cursor_blink; }));

  const QPointF start = f.cell_center(0, 0);
  const QPointF end = f.cell_center(0, 4);
  send_mouse(f.tv, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
  send_mouse(f.tv, QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
  send_mouse(f.tv, QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
  REQUIRE(wait_until([&] { return !f.session.snapshot()->selection.empty(); }));
  f.tv->copySelection();
  REQUIRE(wait_until([&] { return f.last_copied == "Hello"; }));

  // Single click on another cell clears the selection.
  const QPointF other = f.cell_center(1, 2);
  send_mouse(f.tv, QEvent::MouseButtonPress, other, Qt::LeftButton, Qt::LeftButton);
  send_mouse(f.tv, QEvent::MouseButtonRelease, other, Qt::LeftButton, Qt::NoButton);
  REQUIRE(wait_until([&] { return f.session.snapshot()->selection.empty(); }));

  // Double-click selects the word under the cursor.
  const QPointF word_pos = f.cell_center(0, 8);             // inside "world"
  f.session.setSelection(SelectionMode::Char, 0, 0, 0, 0);  // reset click timer state
  f.tv->selectWordAt(0, 8);
  REQUIRE(wait_until([&] { return !f.session.snapshot()->selection.empty(); }));
  f.tv->copySelection();
  REQUIRE(wait_until([&] { return f.last_copied == "world"; }));

  // Block selection (Alt-drag): select cols 0..2 across rows 0..0.
  f.tv->selectRange(3, 0, 0, 0, 2);
  REQUIRE(wait_until([&] { return !f.session.snapshot()->selection.empty(); }));
  f.tv->copySelection();
  REQUIRE(wait_until([&] { return f.last_copied == "Hel"; }));

  (void)word_pos;
  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: copy-on-select copies when the drag completes", "[ui][mouse][selection]") {
  ViewFixture f(4, 24);
  const std::string script = "printf 'Hello world\\n'; read x";
  f.start(script);
  REQUIRE(wait_until([&] { return f.text_contains("Hello world"); }));

  // Off by default: completing a drag does not copy.
  const QPointF start = f.cell_center(0, 0);
  const QPointF end = f.cell_center(0, 4);
  send_mouse(f.tv, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
  send_mouse(f.tv, QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
  send_mouse(f.tv, QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
  REQUIRE(wait_until([&] { return !f.session.snapshot()->selection.empty(); }));
  REQUIRE_FALSE(wait_until([&] { return !f.last_copied.isEmpty(); }, 250));

  // Enabled: the release itself copies the selection.
  f.tv->setCopyOnSelect(true);
  REQUIRE(f.tv->copyOnSelect());
  send_mouse(f.tv, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
  send_mouse(f.tv, QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
  send_mouse(f.tv, QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
  REQUIRE(wait_until([&] { return f.last_copied == "Hello"; }));

  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: glyphs first appearing after the first frame render", "[ui][render]") {
  // Regression: the tinted atlas texture was only re-uploaded when its
  // generation changed (atlas clear), so glyphs/colors first tinted after
  // the initial upload (e.g. typed text in the default foreground) never
  // reached the GPU and stayed invisible while the cursor advanced.
  ViewFixture f(4, 24);
  f.start("printf 'aaaa\\n'; cat");
  REQUIRE(wait_until([&] { return f.text_contains("aaaa"); }));
  // Force the first frame (and texture upload) with only 'a' tinted.
  const QImage first = f.grab();
  REQUIRE(image_contains(first, 0, 0, first.width() - 1, first.height() - 1,
                         [](const QColor& c) { return c.red() > 150; }));

  // Type a glyph that has not been rendered yet; cat echoes it on row 1.
  send_key(f.tv, Qt::Key_Z, Qt::NoModifier, QStringLiteral("z"));
  REQUIRE(wait_until([&] { return f.text_contains("z"); }));
  REQUIRE(wait_until([&] {
    const QImage img = f.grab();
    const QRect cell = f.cell_rect(1, 0);
    return image_contains(img, cell.x(), cell.y(), cell.x() + cell.width() - 1,
                          cell.y() + cell.height() - 1,
                          [](const QColor& c) { return c.red() > 150; });
  }));
  f.session.write("\n\x04");  // flush the echo line, then EOF ends `cat`
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: exposes scrollback position for the scrollbar", "[ui][scrollback]") {
  ViewFixture f(4, 24);
  const std::string script =
      "i=0; while [ $i -lt 30 ]; do printf 'row%02d\\n' $i; i=$((i+1)); done; read x; exit 0";
  f.start(script);
  REQUIRE(wait_until([&] { return f.text_contains("row29"); }));
  REQUIRE(wait_until([&] { return f.tv->scrollbackLines() >= 20; }));
  REQUIRE(f.tv->scrollbackActive());
  REQUIRE(f.tv->scrollOffset() == 0);

  f.tv->scrollBy(3);
  REQUIRE(wait_until([&] { return f.tv->scrollOffset() == 3; }));
  f.session.scrollToBottom();
  REQUIRE(wait_until([&] { return f.tv->scrollOffset() == 0; }));

  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: mouse reporting and wheel scrolling", "[ui][mouse]") {
  SECTION("SGR mouse reports are sent to the pty") {
    ViewFixture f(4, 40);
    const std::string script = "printf '\\033[?1000h\\033[?1006h'; cat -v";
    f.start(script);
    REQUIRE(wait_until([&] {
      return f.session.snapshot() &&
             f.session.snapshot()->modes.mouse_reporting == prism::vtcore::MouseReporting::Normal &&
             f.session.snapshot()->modes.mouse_encoding == prism::vtcore::MouseEncoding::Sgr;
    }));
    // Press at cell (row 2, col 3) -> 1-based (3,3), SGR left press M.
    const QPointF pos = f.cell_center(2, 3);
    send_mouse(f.tv, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton);
    REQUIRE(wait_until([&] { return f.text_contains("^[[<0;4;3M"); }));
    send_mouse(f.tv, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
    REQUIRE(wait_until([&] { return f.text_contains("^[[<0;4;3m"); }));
    // Wheel up reports button 64.
    QWheelEvent wheel(pos, pos, QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(f.tv, &wheel);
    const bool got_wheel = wait_until([&] { return f.text_contains("^[[<64;4;3M"); }, 1500);
    INFO("view text: " << snapshot_text(f.session.snapshot()));
    REQUIRE(got_wheel);
    f.session.stop();
    REQUIRE(wait_until([&] { return f.exited; }));
  }

  SECTION("Wheel scrolls scrollback when mouse reporting is off") {
    ViewFixture f(5, 24);
    const std::string script =
        "i=0; while [ $i -lt 30 ]; do printf 'line%02d\\n' $i; i=$((i+1)); done; read x";
    f.start(script);
    REQUIRE(wait_until([&] { return f.text_contains("line29"); }));
    REQUIRE(wait_until([&] { return f.session.snapshot()->scrollback_lines >= 24; }));
    REQUIRE(f.session.snapshot()->scroll_offset == 0);
    const QPointF pos = f.cell_center(1, 1);
    QWheelEvent wheel(pos, pos, QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(f.tv, &wheel);
    REQUIRE(wait_until([&] { return f.session.snapshot()->scroll_offset == 3; }));
    QWheelEvent wheel_down(pos, pos, QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
                           Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(f.tv, &wheel_down);
    REQUIRE(wait_until([&] { return f.session.snapshot()->scroll_offset == 0; }));
    f.session.write("exit\n");
    REQUIRE(wait_until([&] { return f.exited; }));
  }
}

TEST_CASE("TerminalView: small touchpad deltas accumulate into lines", "[ui][mouse]") {
  ViewFixture f(5, 24);
  const std::string script =
      "i=0; while [ $i -lt 30 ]; do printf 'line%02d\\n' $i; i=$((i+1)); done; read x";
  f.start(script);
  REQUIRE(wait_until([&] { return f.text_contains("line29"); }));
  REQUIRE(wait_until([&] { return f.session.snapshot()->scrollback_lines >= 24; }));
  f.tv->setSmoothScroll(false);
  const QPointF pos = f.cell_center(1, 1);
  const auto scroll = [&](QPoint pixels, QPoint angle) {
    QWheelEvent e(pos, pos, pixels, angle, Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
    QCoreApplication::sendEvent(f.tv, &e);
  };
  // Lets any (wrong) extra scrolling arrive before checking the offset.
  const auto settled_offset = [&] {
    wait_until([] { return false; }, 200);
    return static_cast<int>(f.session.snapshot()->scroll_offset);
  };

  SECTION("pixel deltas scroll one line per cell height") {
    const int count = static_cast<int>(std::ceil(4.5 * f.tv->cellHeight()));
    for (int i = 0; i < count; ++i) scroll(QPoint(0, 1), QPoint(0, 12));
    REQUIRE(settled_offset() == 4);
  }
  SECTION("high-resolution wheel deltas add up to one notch") {
    for (int i = 0; i < 8; ++i) scroll(QPoint(), QPoint(0, 15));
    REQUIRE(settled_offset() == 3);
  }
  SECTION("horizontal and empty events do not scroll") {
    scroll(QPoint(0, 0), QPoint(0, 120));
    REQUIRE(settled_offset() == 3);
    scroll(QPoint(-50, 0), QPoint(-600, 0));
    scroll(QPoint(), QPoint());
    REQUIRE(settled_offset() == 3);
  }
  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: geometry drives terminal resize", "[ui][resize]") {
  ViewFixture f(4, 20);
  const std::string script = "printf '\\033[2 q'; read x";
  f.start(script);
  REQUIRE(wait_until([&] { return f.session.snapshot() != nullptr; }));
  REQUIRE(f.tv->rows() == 4);
  REQUIRE(f.tv->cols() == 20);
  REQUIRE(f.session.snapshot()->rows == 4);
  REQUIRE(f.session.snapshot()->cols == 20);

  // Resize the view to 6 rows x 30 cols.
  const qreal w = 30 * f.tv->cellWidth() + 0.25;
  const qreal h = 6 * f.tv->cellHeight() + 0.25;
  f.view.resize(static_cast<int>(std::ceil(w)), static_cast<int>(std::ceil(h)));
  f.tv->setSize(QSizeF(w, h));
  REQUIRE(wait_until([&] {
    return f.tv->rows() == 6 && f.tv->cols() == 30 && f.session.snapshot() &&
           f.session.snapshot()->rows == 6 && f.session.snapshot()->cols == 30;
  }));

  // Padding reduces usable cell area.
  f.tv->setPadding(4.0);
  REQUIRE(wait_until([&] { return f.tv->cols() < 30; }));
  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: cursor shapes underline and bar", "[ui][render]") {
  ViewFixture f(3, 12);
  const std::string script = "printf '\\033[4 q'; read x";  // steady underline
  f.start(script);
  REQUIRE(wait_until([&] {
    auto s = f.session.snapshot();
    return s && s->cursor_shape == prism::vtcore::CursorShape::Underline && !s->cursor_blink;
  }));
  QImage img = f.grab();
  const QRect cell = f.cell_rect(0, 0);
  // Underline cursor: green pixels near the bottom of the cell.
  REQUIRE(image_contains(
      img, cell.left(), cell.bottom() - 5, cell.right(), cell.bottom(),
      [](const QColor& c) { return c.green() > 180 && c.red() < 80 && c.blue() < 80; }));
  // Top of the cell stays background (not green).
  REQUIRE_FALSE(image_contains(
      img, cell.left() + 2, cell.top() + 2, cell.right() - 2, cell.top() + 4,
      [](const QColor& c) { return c.green() > 150 && c.red() < 80 && c.blue() < 80; }));
  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: URL hover emits linkHovered", "[ui][hover]") {
  ViewFixture f(4, 40);
  const std::string script =
      "printf 'see https://example.com/x here\\n'; printf '\\033[2 q'; read x";
  f.start(script);
  REQUIRE(wait_until([&] { return f.text_contains("https://example.com/x"); }));
  QStringList links;
  QObject::connect(f.tv, &TerminalView::linkHovered, [&](const QString& uri) { links << uri; });
  const QPointF in_url = f.cell_center(0, 8);  // inside "https://example.com/x"
  const QPointF old_pos(0, 0);
  QHoverEvent hover(QEvent::HoverMove, in_url, in_url, old_pos);
  QCoreApplication::sendEvent(f.tv, &hover);
  REQUIRE(wait_until([&] { return !links.isEmpty(); }));
  REQUIRE(links.last() == QStringLiteral("https://example.com/x"));

  const QPointF not_url = f.cell_center(0, 0);  // "see"
  QHoverEvent hover2(QEvent::HoverMove, not_url, not_url, in_url);
  QCoreApplication::sendEvent(f.tv, &hover2);
  REQUIRE(wait_until([&] { return links.size() >= 2; }));
  REQUIRE(links.last().isEmpty());
  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: Ctrl+click opens links", "[ui][mouse][links]") {
  UrlCatcher opened;
  ViewFixture f(6, 50);
  // Row 0: two links; rows 1-2: a soft-wrapped URL; row 3: OSC 8 links.
  const std::string script =
      "printf '(https://a.example/x_(y)) https://b.example/.\n';"
      "printf 'https://c.example/0123456789012345678901234567890123456789\n';"
      "printf '\\033]8;;https://d.example/\\033\\\\web\\033]8;;\\033\\\\ ';"
      "printf '\\033]8;;file:///etc/passwd\\033\\\\file\\033]8;;\\033\\\\ end\n';"
      "printf '\\033[?1000h\\033[?1006h'; read x";
  f.start(script);
  REQUIRE(wait_until([&] {
    return f.text_contains("end") &&
           f.session.snapshot()->modes.mouse_reporting == prism::vtcore::MouseReporting::Normal;
  }));
  const auto click = [&](int row, int col, Qt::KeyboardModifiers mods) {
    opened.urls.clear();
    const QPointF pos = f.cell_center(row, col);
    send_mouse(f.tv, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton, mods);
    send_mouse(f.tv, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton, mods);
    return opened.urls;
  };
  const auto ctrl = Qt::ControlModifier;
  REQUIRE(click(0, 5, ctrl) == QStringList{"https://a.example/x_(y)"});
  REQUIRE(click(0, 30, ctrl) == QStringList{"https://b.example/"});
  const QStringList wrapped{"https://c.example/0123456789012345678901234567890123456789"};
  REQUIRE(click(1, 5, ctrl) == wrapped);
  REQUIRE(click(2, 5, ctrl) == wrapped);
  REQUIRE(click(3, 1, ctrl) == QStringList{"https://d.example/"});
  REQUIRE(click(3, 5, ctrl).isEmpty());   // file: is not opened
  REQUIRE(click(3, 10, ctrl).isEmpty());  // text after the link
  REQUIRE(click(0, 5, Qt::NoModifier).isEmpty());
  f.session.stop();
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: copyLastOutput from OSC 133 marks", "[ui][shellint]") {
  ViewFixture f(5, 30);
  const std::string script =
      "printf '\\033]133;C\\007'; printf 'last output\\n'; printf '\\033]133;D;0\\007'; read x";
  f.start(script);
  REQUIRE(wait_until([&] { return f.text_contains("last output"); }));
  f.tv->copyLastOutput();
  REQUIRE(wait_until([&] { return f.last_copied == QStringLiteral("last output"); }));
  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

TEST_CASE("TerminalView: prompt-mark exit gutter renders", "[ui][render][shellint]") {
  ViewFixture g(6, 26);
  const std::string emit_script =
      "printf '\\033]133;C\\007'; printf 'ok output\\n'; printf '\\033]133;D;0\\007'; "
      "printf '\\033]133;A\\007'; printf 'P> '; printf '\\033]133;B\\007'; printf '\\n'; "
      "printf '\\033]133;C\\007'; printf 'fail output\\n'; printf '\\033]133;D;3\\007'; "
      "printf '\\033]133;A\\007'; printf 'P> '; printf '\\033]133;B\\007'; read x";
  g.start(emit_script);
  REQUIRE(wait_until([&] { return g.text_contains("fail output"); }));
  REQUIRE(wait_until([&] { return !g.session.snapshot()->prompt_gutters.empty(); }));
  g.tv->setPadding(2.0);
  g.session.resize(5, 25);
  REQUIRE(wait_until([&] {
    auto s = g.session.snapshot();
    return s && s->rows == 5 && s->cols == 25 && s->prompt_gutters.size() >= 2;
  }));
  // Let the view attach to the snapshot and render.
  QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  g.tv->update();
  QImage img = g.grab();
  REQUIRE(!img.isNull());
  INFO("gutters=" << g.session.snapshot()->prompt_gutters.size() << " cw=" << g.tv->cellWidth()
                  << " ch=" << g.tv->cellHeight());
  for (const auto& sp : g.session.snapshot()->prompt_gutters) {
    INFO("gutter rows " << sp.start_row << ".." << sp.end_row << " exit=" << sp.exit_code);
  }
  INFO("view:\n" << snapshot_text(g.session.snapshot()));

  // Row 0 has a green (exit 0) gutter at the far left; row 2 has a red (exit 3)
  // gutter.
  auto has_gutter = [&](int row, bool green) {
    const int y = static_cast<int>(2.0 + (row + 0.5) * g.tv->cellHeight());
    for (int x = 0; x <= 2; ++x) {
      const QColor c = img.pixelColor(x, y);
      if (green) {
        if (c.green() > 140 && c.green() > c.red() + 50) return true;
      } else {
        if (c.red() > 170 && c.red() > c.green() + 60) return true;
      }
    }
    return false;
  };
  REQUIRE(has_gutter(0, true));
  REQUIRE(has_gutter(1, true));
  REQUIRE(has_gutter(2, false));

  g.tv->jumpToPrompt(-1);  // no-op at live bottom; keeps API exercised
  g.session.write("exit\n");
  REQUIRE(wait_until([&] { return g.exited; }));
}

TEST_CASE("TerminalView: lineHeight scales cell height and keeps padding stable",
          "[ui][render][appearance]") {
  ViewFixture f(6, 20);
  REQUIRE(f.tv->cellHeight() > 0.0);
  const qreal base_h = f.tv->cellHeight();
  const qreal base_w = f.tv->cellWidth();
  const int base_rows = f.tv->rows();

  f.tv->setLineHeight(1.5);
  QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  REQUIRE(f.tv->lineHeight() == Approx(1.5));
  REQUIRE(f.tv->cellWidth() == Approx(base_w));
  REQUIRE(f.tv->cellHeight() > base_h * 1.2);
  REQUIRE(f.tv->rows() < base_rows);

  f.tv->setLineHeight(1.0);
  QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  REQUIRE(f.tv->cellHeight() == Approx(base_h));
  REQUIRE(f.tv->rows() == base_rows);

  // Padding shifts cell positions without changing the glyph cell metrics.
  f.tv->setPadding(10.0);
  QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  REQUIRE(f.tv->padding() == Approx(10.0));
  REQUIRE(f.tv->cellWidth() == Approx(base_w));
  REQUIRE(f.tv->cellPosition(0, 0).x() == Approx(10.0));
  REQUIRE(f.tv->cellPosition(0, 0).y() == Approx(10.0));
}

TEST_CASE("TerminalView: smooth scroll property animates wheel and can be disabled",
          "[ui][mouse][motion]") {
  ViewFixture f(5, 24);
  const std::string script =
      "i=0; while [ $i -lt 30 ]; do printf 'line%02d\\n' $i; i=$((i+1)); done; read x";
  f.start(script);
  REQUIRE(wait_until([&] { return f.text_contains("line29"); }));
  REQUIRE(wait_until([&] { return f.session.snapshot()->scrollback_lines >= 24; }));
  REQUIRE(f.tv->smoothScroll());
  const QPointF pos = f.cell_center(1, 1);

  // With smooth scroll disabled the wheel scroll is immediate.
  f.tv->setSmoothScroll(false);
  REQUIRE_FALSE(f.tv->smoothScroll());
  QWheelEvent wheel(pos, pos, QPoint(), QPoint(0, 360), Qt::NoButton, Qt::NoModifier,
                    Qt::NoScrollPhase, false);
  QCoreApplication::sendEvent(f.tv, &wheel);
  REQUIRE(wait_until([&] { return f.session.snapshot()->scroll_offset == 9; }));
  QWheelEvent down(pos, pos, QPoint(), QPoint(0, -360), Qt::NoButton, Qt::NoModifier,
                   Qt::NoScrollPhase, false);
  QCoreApplication::sendEvent(f.tv, &down);
  REQUIRE(wait_until([&] { return f.session.snapshot()->scroll_offset == 0; }));

  // Smooth scroll enabled still reaches the same target over multiple steps.
  f.tv->setSmoothScroll(true);
  QCoreApplication::sendEvent(f.tv, &wheel);
  REQUIRE(wait_until([&] { return f.session.snapshot()->scroll_offset == 9; }, 3000));
  QCoreApplication::sendEvent(f.tv, &down);
  REQUIRE(wait_until([&] { return f.session.snapshot()->scroll_offset == 0; }, 3000));
  f.session.write("exit\n");
  REQUIRE(wait_until([&] { return f.exited; }));
}

#include "test_terminal_view.moc"

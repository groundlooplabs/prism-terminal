// SPDX-License-Identifier: MIT
// Session integration tests: worker thread, PTY, snapshots, selection, search,
// OSC 52 policy (T2.1, T2.5, T2.6).
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QThread>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "prism/session/session.hpp"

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
  return true;
}

std::string view_text(const std::shared_ptr<const Snapshot>& snap) {
  if (!snap) return {};
  std::string out;
  for (const auto& row : snap->view) {
    std::string line;
    for (const auto& cell : row.cells) {
      if (cell.is_continuation()) continue;
      if (cell.codepoint != 0) prism::vtcore::append_utf8(line, cell.codepoint);
      if (cell.combining != 0) prism::vtcore::append_utf8(line, cell.combining);
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    out += line;
    out.push_back('\n');
  }
  return out;
}

struct Harness {
  Session session;
  int exit_code = -1;
  int exit_signal = -1;
  bool exited = false;
  int bells = 0;
  int prompt_marks = 0;
  int last_mark_kind = -1;
  int last_mark_exit = -1;
  int search_total = -1;
  int search_current = -1;
  int clipboard_writes = 0;
  QString clipboard_selection;
  QString clipboard_text;
  QString last_signal_text;
  QString failure;
  int snapshots = 0;

  Harness() {
    QObject::connect(&session, &Session::exited, [this](int code, int sig) {
      exited = true;
      exit_code = code;
      exit_signal = sig;
    });
    QObject::connect(&session, &Session::bell, [this]() { ++bells; });
    QObject::connect(&session, &Session::promptMark, [this](int kind, int code) {
      ++prompt_marks;
      last_mark_kind = kind;
      last_mark_exit = code;
    });
    QObject::connect(&session, &Session::searchResultsChanged, [this](int total, int current) {
      search_total = total;
      search_current = current;
    });
    QObject::connect(&session, &Session::clipboardWritten,
                     [this](const QString& sel, const QString& text) {
                       ++clipboard_writes;
                       clipboard_selection = sel;
                       clipboard_text = text;
                     });
    QObject::connect(&session, &Session::textCopied,
                     [this](const QString& text) { last_signal_text = text; });
    QObject::connect(&session, &Session::startFailed,
                     [this](const QString& err) { failure = err; });
    QObject::connect(&session, &Session::snapshotReady, [this]() { ++snapshots; });
  }

  bool start(const std::string& shell, std::vector<std::string> args, int rows, int cols) {
    prism::pty::Profile p;
    p.shell = shell;
    p.args = std::move(args);
    session.start(p, rows, cols);
    return wait_until([&] { return session.snapshot() != nullptr; });
  }

  bool view_contains(const std::string& needle) {
    return view_text(session.snapshot()).find(needle) != std::string::npos;
  }
};

}  // namespace

TEST_CASE("Session: run script, snapshot, title, cwd, prompt marks, bell, exit",
          "[session][integration]") {
  Harness h;
  QString title;
  QString cwd;
  QObject::connect(&h.session, &Session::titleChanged, [&]() { title = h.session.title(); });
  QObject::connect(&h.session, &Session::cwdChanged, [&]() { cwd = h.session.cwd(); });

  const std::string script =
      "printf 'hello session\\n';"
      "printf '\\033]0;my title\\007';"
      "printf '\\033]7;file:///tmp\\007';"
      "printf '\\033]133;A\\007';"
      "printf '\\033]133;B\\007';"
      "printf '\\033]133;C\\007';"
      "printf '\\033]133;D;4\\007';"
      "printf '\\007';"
      "exit 4";
  REQUIRE(h.start("/bin/sh", {"-c", script}, 6, 30));
  REQUIRE(wait_until([&] { return h.exited; }));
  REQUIRE(wait_until([&] { return h.session.title() == "my title"; }));
  REQUIRE(h.session.cwd() == "/tmp");
  REQUIRE(title == "my title");
  REQUIRE(cwd == "/tmp");
  REQUIRE(h.session.title() == "my title");
  REQUIRE(wait_until([&] { return h.view_contains("hello session"); }));
  REQUIRE(h.bells == 1);
  REQUIRE(h.prompt_marks == 4);
  REQUIRE(h.last_mark_kind == 3);  // CommandEnd
  REQUIRE(h.last_mark_exit == 4);
  REQUIRE(h.exit_code == 4);
  REQUIRE(h.exit_signal == 0);
  REQUIRE(!h.session.isRunning());
  const auto snap = h.session.snapshot();
  REQUIRE(snap->rows == 6);
  REQUIRE(snap->cols == 30);
  REQUIRE(snap->title == "my title");
}

TEST_CASE("Session: interactive shell, write, resize, stty size, exit", "[session][integration]") {
  Harness h;
  REQUIRE(h.start("/bin/sh", {}, 6, 30));
  REQUIRE(h.session.isRunning());
  REQUIRE(h.session.rows() == 6);
  REQUIRE(h.session.cols() == 30);

  h.session.write("printf 'PR''OMPT_OK\\n'\n");
  REQUIRE(wait_until([&] { return h.view_contains("PROMPT_OK"); }));

  h.session.resize(8, 40);
  REQUIRE(wait_until([&] {
    auto s = h.session.snapshot();
    return s && s->rows == 8 && s->cols == 40;
  }));
  REQUIRE(h.session.rows() == 8);
  REQUIRE(h.session.cols() == 40);

  h.session.write("stty size; echo SZ''DONE\n");
  REQUIRE(wait_until([&] { return h.view_contains("SZDONE"); }));
  REQUIRE(h.view_contains("8 40"));

  h.session.write("exit 5\n");
  REQUIRE(wait_until([&] { return h.exited; }));
  REQUIRE(h.exit_code == 5);
  REQUIRE(!h.session.isRunning());
}

TEST_CASE("Session: scrollback scrollBy/scrollToBottom", "[session][scrollback]") {
  Harness h;
  const std::string script =
      "i=0; while [ $i -lt 50 ]; do printf 'line%02d\\n' $i; i=$((i+1)); done; read x; exit 0";
  REQUIRE(h.start("/bin/sh", {"-c", script}, 10, 30));
  REQUIRE(wait_until([&] { return h.view_contains("line49"); }));
  REQUIRE(wait_until([&] { return h.session.snapshot()->scrollback_lines >= 41; }));

  auto snap = h.session.snapshot();
  REQUIRE(snap->scroll_offset == 0);
  REQUIRE(snap->rows == 10);
  const std::uint64_t first_screen = snap->first_screen_line;

  h.session.scrollBy(5);
  REQUIRE(wait_until([&] { return h.session.snapshot()->scroll_offset == 5; }));
  snap = h.session.snapshot();
  REQUIRE(snap->first_view_line == first_screen - 5);
  REQUIRE(snap->view[0].cells[0].codepoint == 'l');
  REQUIRE(view_text(snap).find("line36\n") != std::string::npos);
  REQUIRE(view_text(snap).find("line38\n") != std::string::npos);

  // Clamp to the top of scrollback.
  h.session.scrollBy(100000);
  REQUIRE(wait_until([&] {
    return h.session.snapshot()->scroll_offset ==
           static_cast<int>(h.session.snapshot()->scrollback_lines);
  }));
  REQUIRE(h.session.snapshot()->first_view_line == 0);

  h.session.scrollToBottom();
  REQUIRE(wait_until([&] { return h.session.snapshot()->scroll_offset == 0; }));
  REQUIRE(h.view_contains("line49"));

  // Typing jumps back to the bottom too.
  h.session.scrollBy(3);
  REQUIRE(wait_until([&] { return h.session.snapshot()->scroll_offset == 3; }));
  h.session.write("exit\n");
  REQUIRE(wait_until([&] { return h.session.snapshot()->scroll_offset == 0; }));
  REQUIRE(wait_until([&] { return h.exited; }));
  REQUIRE(h.exit_code == 0);
}

TEST_CASE("Session: terminal settings apply live (scrollback limit, cursor style)",
          "[session][integration]") {
  Harness h;
  const std::string script =
      "i=0; while [ $i -lt 50 ]; do printf 'line%02d\\n' $i; i=$((i+1)); done; read x; exit 0";
  REQUIRE(h.start("/bin/sh", {"-c", script}, 10, 30));
  REQUIRE(wait_until([&] { return h.view_contains("line49"); }));
  REQUIRE(wait_until([&] { return h.session.snapshot()->scrollback_lines >= 41; }));

  TerminalSettings settings;
  settings.scrollback_lines = 5;
  settings.cursor_shape = prism::vtcore::CursorShape::Bar;
  settings.cursor_blink = false;
  h.session.setTerminalSettings(settings);
  REQUIRE(h.session.terminalSettings().scrollback_lines == 5);
  REQUIRE(wait_until([&] {
    const auto snap = h.session.snapshot();
    return snap && snap->scrollback_lines <= 5 &&
           snap->cursor_shape == prism::vtcore::CursorShape::Bar && !snap->cursor_blink;
  }));

  h.session.write("exit\n");
  REQUIRE(wait_until([&] { return h.exited; }));
  REQUIRE(h.exit_code == 0);
}

TEST_CASE("Session: selection modes and copy", "[session][selection][integration]") {
  Harness h;
  const std::string script = "printf 'hello world\\nsecond line\\n'; read x";
  REQUIRE(h.start("/bin/sh", {"-c", script}, 6, 30));
  REQUIRE(wait_until([&] { return h.view_contains("second line"); }));
  auto snap = h.session.snapshot();
  const std::uint64_t base = snap->first_view_line;
  // Locate the rows containing the text (prompt/command echo may be absent in
  // non-interactive sh, so content starts at row 0).
  REQUIRE(snap->view[0].cells[0].codepoint == 'h');
  REQUIRE(view_text(snap).find("second line") != std::string::npos);

  // Char selection "hello".
  h.session.setSelection(SelectionMode::Char, base, 0, base, 4);
  REQUIRE(wait_until([&] { return !h.session.snapshot()->selection.empty(); }));
  h.session.copySelection();
  REQUIRE(wait_until([&] { return h.last_signal_text == "hello"; }));
  REQUIRE(h.session.lastCopiedText() == "hello");

  // Multi-line "world\nsecond".
  h.session.setSelection(SelectionMode::Char, base, 6, base + 1, 5);
  REQUIRE(wait_until([&] {
    const auto s = h.session.snapshot();
    return s->selection.size() == 2;
  }));
  h.session.copySelection();
  REQUIRE(wait_until([&] { return h.last_signal_text == "world\nsecond"; }));

  // Word selection "world".
  h.session.setSelection(SelectionMode::Word, base, 8, base, 8);
  REQUIRE(wait_until([&] { return h.session.snapshot()->selection.size() == 1; }));
  h.session.copySelection();
  REQUIRE(wait_until([&] { return h.last_signal_text == "world"; }));

  // Line selection.
  h.session.setSelection(SelectionMode::Line, base + 1, 3, base + 1, 3);
  REQUIRE(wait_until([&] {
    const auto s = h.session.snapshot();
    return s->selection.size() == 1 && s->selection[0].start_col == 0 &&
           s->selection[0].end_col == 30;
  }));
  h.session.copySelection();
  REQUIRE(wait_until([&] { return h.last_signal_text == "second line"; }));

  // Block selection "he\nse".
  h.session.setSelection(SelectionMode::Block, base, 0, base + 1, 1);
  REQUIRE(wait_until([&] {
    const auto s = h.session.snapshot();
    return s->selection.size() == 2 && s->selection[0].block;
  }));
  h.session.copySelection();
  REQUIRE(wait_until([&] { return h.last_signal_text == "he\nse"; }));

  // Clear.
  h.session.clearSelection();
  REQUIRE(wait_until([&] { return h.session.snapshot()->selection.empty(); }));

  h.session.write("exit\n");
  REQUIRE(wait_until([&] { return h.exited; }));
}

TEST_CASE("Session: search scrollback, navigation, regex", "[session][search][integration]") {
  Harness h;
  const std::string script =
      "i=0; while [ $i -lt 30 ]; do "
      "if [ $i -eq 5 ] || [ $i -eq 25 ]; then printf 'needle at %02d\\n' $i; "
      "else printf 'line %02d\\n' $i; fi; i=$((i+1)); done; read x";
  REQUIRE(h.start("/bin/sh", {"-c", script}, 8, 30));
  REQUIRE(wait_until([&] { return h.session.snapshot()->scrollback_lines >= 20; }));

  h.session.search("needle", false, true);
  REQUIRE(wait_until([&] { return h.search_total == 2 && h.search_current == 0; }));
  REQUIRE(wait_until([&] { return h.session.snapshot()->search_spans.size() == 1; }));
  auto snap = h.session.snapshot();
  REQUIRE(view_text(snap).find("needle at 05") != std::string::npos);
  REQUIRE(snap->search_spans[0].current);
  REQUIRE(snap->scroll_offset > 0);

  h.session.searchNext();
  REQUIRE(wait_until([&] { return h.search_current == 1; }));
  REQUIRE(wait_until(
      [&] { return view_text(h.session.snapshot()).find("needle at 25") != std::string::npos; }));
  snap = h.session.snapshot();
  REQUIRE(snap->search_spans.size() == 1);
  REQUIRE(snap->search_spans[0].current);

  h.session.searchNext();  // wraps to first
  REQUIRE(wait_until([&] { return h.search_current == 0; }));
  REQUIRE(wait_until(
      [&] { return view_text(h.session.snapshot()).find("needle at 05") != std::string::npos; }));

  h.session.searchPrevious();  // back to last
  REQUIRE(wait_until([&] { return h.search_current == 1; }));

  // Regex search across lines 20..29 except the needle line: 9 matches.
  h.session.search("line 2[0-9]", true, true);
  REQUIRE(wait_until([&] { return h.search_total == 9; }));

  // Invalid regex -> no matches, no crash.
  h.session.search("([", true, true);
  REQUIRE(wait_until([&] { return h.search_total == 0 && h.search_current == -1; }));
  REQUIRE(wait_until([&] { return h.session.snapshot()->search_spans.empty(); }));

  // Case-insensitive literal.
  h.session.search("NEEDLE", false, false);
  REQUIRE(wait_until([&] { return h.search_total == 2; }));
  h.session.clearSearch();
  REQUIRE(wait_until([&] { return h.search_total == 0; }));
  REQUIRE(wait_until([&] { return h.session.snapshot()->search_spans.empty(); }));

  h.session.write("exit\n");
  REQUIRE(wait_until([&] { return h.exited; }));
}

TEST_CASE("Session: OSC 52 policy gating", "[session][clipboard][integration]") {
  SECTION("WriteOnly allows writes") {
    Harness h;
    const std::string script = "printf '\\033]52;c;aGVsbG8=\\007'; printf 'done\\n'; read x";
    REQUIRE(h.start("/bin/sh", {"-c", script}, 6, 30));
    REQUIRE(wait_until([&] { return h.clipboard_writes == 1; }));
    REQUIRE(h.clipboard_selection == "c");
    REQUIRE(h.clipboard_text == "hello");
    REQUIRE(h.session.lastCopiedText() == "hello");
    REQUIRE(wait_until([&] { return h.view_contains("done"); }));
    h.session.write("exit\n");
    REQUIRE(wait_until([&] { return h.exited; }));
  }

  SECTION("Off denies writes") {
    Harness h;
    h.session.setOsc52Policy(Session::Osc52Policy::Off);
    const std::string script = "printf '\\033]52;c;aGVsbG8=\\007'; printf 'done\\n'; read x";
    REQUIRE(h.start("/bin/sh", {"-c", script}, 6, 30));
    REQUIRE(wait_until([&] { return h.view_contains("done"); }));
    REQUIRE(h.clipboard_writes == 0);
    REQUIRE(h.session.lastCopiedText().isEmpty());
    h.session.write("exit\n");
    REQUIRE(wait_until([&] { return h.exited; }));
  }
}

TEST_CASE("Session: unknown executable exits 127", "[session][integration]") {
  Harness h;
  REQUIRE(h.start("/nonexistent/prism-shell", {}, 4, 20));
  REQUIRE(wait_until([&] { return h.exited; }));
  REQUIRE(h.exit_code == 127);
  REQUIRE(!h.session.isRunning());
}

TEST_CASE("Session: direct command runs without a shell (prism -e)", "[session][integration]") {
  Harness h;
  // The `prism -e <command>` spawn shape: profile shell is the program
  // itself, args are its argv; no shell is involved.
  REQUIRE(h.start("/bin/echo", {"hello-direct-cmd"}, 4, 40));
  REQUIRE(wait_until([&] { return h.view_contains("hello-direct-cmd"); }));
  REQUIRE(wait_until([&] { return h.exited; }));
  REQUIRE(h.exit_code == 0);
  REQUIRE(!h.session.isRunning());
}

TEST_CASE("Session: batching many output lines coalesces snapshots", "[session][perf]") {
  Harness h;
  const std::string script =
      "i=0; while [ $i -lt 3000 ]; do printf 'burst line %04d\\n' $i; i=$((i+1)); done; "
      "printf 'BURST_DONE\\n'; read x";
  QElapsedTimer timer;
  timer.start();
  REQUIRE(h.start("/bin/sh", {"-c", script}, 24, 60));
  REQUIRE(wait_until([&] { return h.view_contains("BURST_DONE"); }, 15000));
  REQUIRE(wait_until([&] { return h.session.snapshot()->scrollback_lines >= 2900; }, 5000));
  REQUIRE(timer.elapsed() < 15000);
  // Coalescing: far fewer published snapshots than printed lines.
  REQUIRE(h.snapshots < 3000);
  h.session.write("exit\n");
  REQUIRE(wait_until([&] { return h.exited; }));
}

TEST_CASE("Session: paste wrap respects bracketed paste mode", "[session][integration]") {
  Harness h;
  const std::string script = "printf '\\033[?2004h'; read x; printf '\\033[?2004l'; exit 0";
  REQUIRE(h.start("/bin/sh", {"-c", script}, 5, 40));
  REQUIRE(wait_until(
      [&] { return h.session.snapshot() && h.session.snapshot()->modes.bracketed_paste; }));
  // Bracketed paste enabled -> payload is wrapped.
  REQUIRE(h.session.pastePayload("a\nb") == "\x1b[200~a\nb\x1b[201~");
  // Unwrap/disable: let `read x` finish, script prints the disable sequence.
  h.session.write("go\n");
  REQUIRE(wait_until([&] { return h.exited; }));
  REQUIRE(wait_until(
      [&] { return h.session.snapshot() && !h.session.snapshot()->modes.bracketed_paste; }));
  REQUIRE(h.session.pastePayload("a\nb") == "a\nb");
}

TEST_CASE("Session: paste writes payload to the pty", "[session][integration]") {
  Harness h;
  REQUIRE(h.start("/bin/sh", {"-c", "read x"}, 5, 30));
  REQUIRE(wait_until([&] { return h.session.snapshot() != nullptr; }));
  REQUIRE(!h.session.snapshot()->modes.bracketed_paste);
  const QByteArray sent = h.session.paste("PASTE_OK\n");
  REQUIRE(sent == "PASTE_OK\n");
  REQUIRE(wait_until([&] { return h.exited; }));
  REQUIRE(h.exit_code == 0);
  REQUIRE(wait_until([&] { return h.view_contains("PASTE_OK"); }));
}

TEST_CASE("Session: copyLastOutput uses OSC 133 C/D marks", "[session][shellint][integration]") {
  Harness h;
  const std::string script =
      "printf '\\033]133;C\\007'; printf 'out one\\nout two\\n'; printf '\\033]133;D;0\\007';"
      "read x;"
      "printf '\\033]133;C\\007'; printf 'second output\\n'; printf '\\033]133;D;0\\007';"
      "read y";
  REQUIRE(h.start("/bin/sh", {"-c", script}, 8, 30));
  REQUIRE(wait_until([&] { return h.view_contains("out two"); }));
  h.session.copyLastOutput();
  REQUIRE(wait_until([&] { return h.last_signal_text == "out one\nout two"; }));

  // Finish the first `read`, let the second command produce output.
  h.session.write("\n");
  REQUIRE(wait_until([&] { return h.view_contains("second output"); }));
  h.session.copyLastOutput();
  REQUIRE(wait_until([&] { return h.last_signal_text == "second output"; }));

  h.session.write("\n");
  REQUIRE(wait_until([&] { return h.exited; }));
}

TEST_CASE("Session: OSC 133 marks drive prompt gutters, separators and jumpToPrompt",
          "[session][shellint][integration]") {
  Harness h;
  const std::string script =
      "i=1; while [ $i -le 12 ]; do "
      "printf '\\033]133;A\\007'; printf 'P%02d> ' $i; printf '\\033]133;B\\007'; printf '\\n'; "
      "printf '\\033]133;C\\007'; printf 'out%02d\\n' $i; "
      "printf '\\033]133;D;%d\\007' $((i % 3)); "
      "i=$((i+1)); done; read x";
  REQUIRE(h.start("/bin/sh", {"-c", script}, 6, 30));
  REQUIRE(wait_until([&] { return h.view_contains("out12"); }));
  REQUIRE(wait_until([&] { return h.session.snapshot()->scrollback_lines >= 10; }));

  // Prompt-mark gutter spans are clipped to the view, with exit codes.
  auto snap = h.session.snapshot();
  REQUIRE_FALSE(snap->prompt_gutters.empty());
  bool saw_ok = false;
  for (const auto& g : snap->prompt_gutters) {
    REQUIRE(g.start_row >= 0);
    REQUIRE(g.end_row >= g.start_row);
    REQUIRE(g.end_row < snap->rows);
    if (g.exit_code == 0) saw_ok = true;
  }
  REQUIRE(saw_ok);

  // Jump to the previous prompt: viewport top lands on a prompt line.
  const std::uint64_t live_first_view = snap->first_view_line;
  h.session.jumpToPrompt(-1);
  REQUIRE(wait_until([&] { return h.session.snapshot()->scroll_offset > 0; }));
  snap = h.session.snapshot();
  REQUIRE(snap->first_view_line < live_first_view);
  const std::string first_line = view_text(snap);
  const auto nl = first_line.find('\n');
  const std::string row0 = first_line.substr(0, nl);
  INFO("row0=[" << row0 << "] offset=" << snap->scroll_offset);
  REQUIRE(row0.size() >= 4);
  REQUIRE(row0[0] == 'P');
  REQUIRE(row0.back() == '>');

  const std::uint64_t top1 = snap->first_view_line;
  const int offset1 = snap->scroll_offset;
  h.session.jumpToPrompt(-1);
  REQUIRE(wait_until([&] { return h.session.snapshot()->first_view_line < top1; }));
  const int offset2 = h.session.snapshot()->scroll_offset;
  REQUIRE(offset2 > offset1);

  // Next prompt goes back toward the live bottom (to the P10 prompt again).
  h.session.jumpToPrompt(1);
  REQUIRE(wait_until([&] {
    return h.session.snapshot()->first_view_line >= top1 &&
           h.session.snapshot()->scroll_offset == offset1;
  }));
  REQUIRE(h.session.snapshot()->scroll_offset == offset1);

  // Repeated next eventually returns to the live bottom.
  for (int i = 0; i < 20 && h.session.snapshot()->scroll_offset > 0; ++i) {
    h.session.jumpToPrompt(1);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    QThread::msleep(2);
  }
  REQUIRE(wait_until([&] { return h.session.snapshot()->scroll_offset == 0; }));
  REQUIRE(h.view_contains("out12"));

  // Previous at the top and next at the bottom are no-ops.
  h.session.jumpToPrompt(1);
  QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  REQUIRE(h.session.snapshot()->scroll_offset == 0);

  h.session.write("exit\n");
  REQUIRE(wait_until([&] { return h.exited; }));
}

TEST_CASE("Session: prompt gutters are suppressed in the alternate screen",
          "[session][shellint][integration]") {
  Harness h;
  // Emit a completed command block on the main screen, then enter the
  // alternate screen (like a TUI): main-screen prompt marks must not leak
  // onto alt-screen rows as stray gutter bars.
  const std::string script =
      "printf '\\033]133;A\\007P> '; printf '\\033]133;B\\007'; "
      "printf '\\033]133;C\\007'; printf 'out\\n'; printf '\\033]133;D;0\\007'; "
      "printf '\\033[?1049h'; printf 'TUI\\n'; read x";
  REQUIRE(h.start("/bin/sh", {"-c", script}, 6, 30));
  REQUIRE(wait_until([&] { return h.view_contains("TUI"); }));
  REQUIRE(wait_until([&] { return h.session.snapshot()->modes.alt_screen; }));
  REQUIRE(h.session.snapshot()->prompt_gutters.empty());
}

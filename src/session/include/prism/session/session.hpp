// SPDX-License-Identifier: MIT
// Prism session — PTY + vtcore on a worker thread, batched snapshots to GUI.
//
// Session is a QObject facade living on the GUI thread. It owns a worker
// thread that drives pty::Process and vtcore::Terminal, coalesces updates into
// immutable Snapshot objects, and emits them to the GUI at most once per
// flush interval (~4 ms). All public methods are thread-safe (they queue onto
// the worker thread); all signals fire on the Session's own thread.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <cstdint>
#include <memory>

#include "prism/pty/process.hpp"
#include "prism/session/selection.hpp"
#include "prism/session/snapshot.hpp"
#include "prism/theme/theme.hpp"
#include "prism/vtcore/terminal.hpp"

class QThread;

namespace prism::session {

class SessionWorker;

/// Terminal behavior settings from config (`[terminal]` in prism.toml):
/// scrollback capacity and the preferred cursor appearance. Applications can
/// still override the cursor with DECSCUSR while they run.
struct TerminalSettings {
  int scrollback_lines = 10000;
  vtcore::CursorShape cursor_shape = vtcore::CursorShape::Block;
  bool cursor_blink = true;
};

/// Shell integration + theme settings passed to newly spawned sessions.
struct ShellIntegrationSettings {
  bool enabled = true;
  bool respect_user_env = true;
  std::optional<theme::Theme> theme;
  std::uint64_t theme_serial = 0;
};

class Session : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString title READ title NOTIFY titleChanged)
  Q_PROPERTY(QString cwd READ cwd NOTIFY cwdChanged)
  Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)
  Q_PROPERTY(int rows READ rows NOTIFY sizeChanged)
  Q_PROPERTY(int cols READ cols NOTIFY sizeChanged)
  Q_PROPERTY(int searchTotal READ searchTotal NOTIFY searchStateChanged)
  Q_PROPERTY(int searchCurrent READ searchCurrent NOTIFY searchStateChanged)

 public:
  /// Policy for OSC 52 clipboard requests from applications (PLAN.md T2.5).
  enum class Osc52Policy {
    Off = 0,        ///< Ignore OSC 52 entirely.
    WriteOnly = 1,  ///< Allow apps to set the clipboard, deny queries.
    ReadWrite = 2,  ///< Allow set and read.
  };
  Q_ENUM(Osc52Policy)

  explicit Session(QObject* parent = nullptr);
  ~Session() override;

  /// Spawn `profile` on the worker thread with an initial terminal size.
  /// Returns immediately; observe isRunning()/snapshotReady().
  void start(const pty::Profile& profile, int rows, int cols);
  /// Ask the child to terminate (SIGTERM by default).
  void stop(int signal = 15);
  /// Configure shell integration/theme used when start() spawns the shell.
  /// Must be called before start() for the initial theme file.
  void setShellIntegration(const ShellIntegrationSettings& settings);
  /// Live theme update: rewrites the session theme file so the next prompt
  /// re-sources it (palette itself is applied app-side via OSC/snapshot).
  void setTheme(const theme::Theme& theme, std::uint64_t serial);
  /// Apply terminal behavior settings (scrollback limit, cursor shape/blink)
  /// to the running terminal and remember them for the next start().
  void setTerminalSettings(const TerminalSettings& settings);
  TerminalSettings terminalSettings() const { return terminal_settings_; }

  bool isRunning() const { return running_; }
  /// Basename of the spawned program/shell (tab-title fallback before the
  /// shell reports a title or cwd), e.g. "zsh".
  QString shellName() const { return shell_name_; }
  int rows() const { return rows_; }
  int cols() const { return cols_; }
  QString title() const { return title_; }
  QString cwd() const { return cwd_; }
  int searchTotal() const { return search_total_; }
  int searchCurrent() const { return search_current_; }

  /// Latest published snapshot (may be null before the first update).
  std::shared_ptr<const Snapshot> snapshot() const { return snapshot_; }

  // ------------------------------------------------------------------ input
  /// Send user input bytes to the pty (keyboard or paste payload). Jumps the
  /// viewport back to live output.
  void write(const QByteArray& data);
  /// Paste text: wraps in bracketed paste markers when the application enabled
  /// mode 2004. Returns the bytes that would be sent (also written).
  Q_INVOKABLE QByteArray paste(const QString& text);
  /// Paste text from QML without using the returned payload.
  Q_INVOKABLE void pasteFromText(const QString& text);
  /// Compute the paste payload without sending it (used for multi-line confirm
  /// flows in the UI).
  QByteArray pastePayload(const QString& text) const;

  void resize(int rows, int cols);
  /// Scroll the viewport by `lines` (positive = up into scrollback).
  Q_INVOKABLE void scrollBy(int lines);
  void scrollToBottom();

  // -------------------------------------------------------------- selection
  /// Set the selection using absolute line ids (Snapshot::first_view_line +
  /// view row). Coordinates are inclusive of the cell under each endpoint.
  void setSelection(SelectionMode mode, std::uint64_t anchor_line, int anchor_col,
                    std::uint64_t extent_line, int extent_col);
  Q_INVOKABLE void clearSelection();
  /// Copy the active selection to the system clipboard (emits textCopied).
  Q_INVOKABLE void copySelection();
  /// Copy the output of the last command delimited by OSC 133;C..D marks.
  Q_INVOKABLE void copyLastOutput();

  // ----------------------------------------------------------------- search
  Q_INVOKABLE void search(const QString& pattern, bool regex = false,
                          bool case_sensitive = false);
  Q_INVOKABLE void searchNext();
  Q_INVOKABLE void searchPrevious();
  Q_INVOKABLE void clearSearch();
  /// Jump the viewport to the previous (direction < 0) or next (direction > 0)
  /// prompt mark (OSC 133;A); jumps to live bottom when no later prompt exists.
  Q_INVOKABLE void jumpToPrompt(int direction);

  // ------------------------------------------------------------- OSC 52 etc
  void setOsc52Policy(Osc52Policy policy) { osc52_policy_ = policy; queueOsc52Policy(); }
  Osc52Policy osc52Policy() const { return osc52_policy_; }

  /// Last text copied via copySelection()/OSC 52 write (for tests and UI).
  QString lastCopiedText() const { return last_copied_text_; }

  // Called on the GUI thread by the worker's queued invocation.
  void applySnapshot(std::shared_ptr<const Snapshot> snapshot);

 signals:
  void snapshotReady();
  void titleChanged();
  void cwdChanged();
  void runningChanged();
  void sizeChanged();
  void bell();
  void exited(int code, int signal);
  void startFailed(const QString& error);
  /// Emitted when a selection was copied to the clipboard.
  void textCopied(const QString& text);
  /// Emitted after an OSC 52 write changed the clipboard.
  void clipboardWritten(const QString& selection, const QString& text);
  void searchResultsChanged(int total, int current);
  void searchStateChanged();
  /// OSC 133 prompt marks (vtcore::PromptMark::Kind as int, exit code).
  void promptMark(int kind, int exit_code);
  /// Selection text after copySelection (also stored in clipboard).
  void selectionCopied(const QString& text);

 private:
  void queueOsc52Policy();

  QThread* thread_ = nullptr;
  SessionWorker* worker_ = nullptr;
  std::shared_ptr<const Snapshot> snapshot_;
  bool running_ = false;
  int rows_ = 0;
  int cols_ = 0;
  QString title_;
  QString cwd_;
  QString shell_name_;
  Osc52Policy osc52_policy_ = Osc52Policy::WriteOnly;
  TerminalSettings terminal_settings_;
  QString last_copied_text_;
  int search_total_ = 0;
  int search_current_ = -1;
  ShellIntegrationSettings integration_;
};

}  // namespace prism::session

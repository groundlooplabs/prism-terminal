// SPDX-License-Identifier: MIT
#include "prism/session/session.hpp"

#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMetaObject>
#include <QSocketNotifier>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "prism/session/search.hpp"
#include "prism/shellint/launcher.hpp"
#include "prism/vtcore/keyboard.hpp"

namespace prism::session {

namespace {

std::atomic<std::uint64_t> g_runtime_counter{0};

std::string base64_encode(std::string_view input) {
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((input.size() + 2) / 3) * 4);
  std::size_t i = 0;
  while (i + 3 <= input.size()) {
    const auto a = static_cast<unsigned char>(input[i]);
    const auto b = static_cast<unsigned char>(input[i + 1]);
    const auto c = static_cast<unsigned char>(input[i + 2]);
    out.push_back(kAlphabet[a >> 2]);
    out.push_back(kAlphabet[((a & 3) << 4) | (b >> 4)]);
    out.push_back(kAlphabet[((b & 15) << 2) | (c >> 6)]);
    out.push_back(kAlphabet[c & 63]);
    i += 3;
  }
  const std::size_t rem = input.size() - i;
  if (rem == 1) {
    const auto a = static_cast<unsigned char>(input[i]);
    out.push_back(kAlphabet[a >> 2]);
    out.push_back(kAlphabet[(a & 3) << 4]);
    out.push_back('=');
    out.push_back('=');
  } else if (rem == 2) {
    const auto a = static_cast<unsigned char>(input[i]);
    const auto b = static_cast<unsigned char>(input[i + 1]);
    out.push_back(kAlphabet[a >> 2]);
    out.push_back(kAlphabet[((a & 3) << 4) | (b >> 4)]);
    out.push_back(kAlphabet[(b & 15) << 2]);
    out.push_back('=');
  }
  return out;
}

bool has_gui_clipboard() {
  return qobject_cast<QGuiApplication*>(QCoreApplication::instance()) != nullptr;
}

void set_system_clipboard(const QString& selection, const QString& text) {
  if (!has_gui_clipboard()) return;
  QClipboard* cb = QGuiApplication::clipboard();
  if (cb == nullptr) return;
  if (selection == QLatin1String("p") || selection == QLatin1String("s")) {
    cb->setText(text, QClipboard::Selection);
  } else {
    cb->setText(text, QClipboard::Clipboard);
  }
}

QString get_system_clipboard(const QString& selection) {
  if (!has_gui_clipboard()) return {};
  QClipboard* cb = QGuiApplication::clipboard();
  if (cb == nullptr) return {};
  if (selection == QLatin1String("p") || selection == QLatin1String("s")) {
    return cb->text(QClipboard::Selection);
  }
  return cb->text(QClipboard::Clipboard);
}

}  // namespace

// ===========================================================================
// Worker (lives on the session thread)
// ===========================================================================

class SessionWorker final : public QObject, public vtcore::Observer {
  Q_OBJECT

 public:
  explicit SessionWorker(Session* session) : session_(session) {}
  ~SessionWorker() override { shutdown(); }

  void start(pty::Profile profile, int rows, int cols, ShellIntegrationSettings settings);
  void startSerial(std::shared_ptr<pty::SerialPort> port, int rows, int cols);
  void startSsh(pty::Profile command, int rows, int cols);
  void reconnect(bool report_failure);
  void disconnectSerial();
  void toggleConnection();
  void sendBreak();
  void stop(int signal);
  void applyTheme(theme::Theme theme, std::uint64_t serial, bool enabled, bool respect_user_env);
  void write(QByteArray data);
  void resize(int rows, int cols);
  void scrollBy(int lines);
  void scrollToBottom();
  void setSelection(SelectionMode mode, std::uint64_t anchor_line, int anchor_col,
                    std::uint64_t extent_line, int extent_col);
  void clearSelection();
  void copySelection();
  void copyLastOutput();
  void search(QString pattern, bool regex, bool case_sensitive);
  void searchStep(int direction);
  void clearSearch();
  void jumpToPrompt(int direction);
  void setOsc52Policy(int policy);
  void applyTerminalSettings(TerminalSettings settings);
  void clipboardReply(QString selection, QString text);
  void shutdown();
  void applyThemePalette(const std::vector<vtcore::Rgb>& palette16);

 signals:
  void titleUpdated(QString title);
  void cwdUpdated(QString cwd);
  void bellRang();
  void exitOccurred(int code, int signal);
  void connectionChanged(bool connected, bool waiting);
  void spawnFailed(QString error);
  void textCopied(QString text);
  void clipboardSetRequested(QString selection, QString text);
  void clipboardQueryRequested(QString selection);
  void searchChanged(int total, int current);
  void promptMarked(int kind, int exit_code);

 private slots:
  void produceSnapshot();

 private:
  // vtcore::Observer (called on the worker thread from Terminal::feed)
  void on_title_changed(std::string_view title, int osc) override;
  void on_bell() override;
  void on_cwd_changed(std::string_view cwd) override;
  void on_prompt_mark(const vtcore::PromptMark& mark) override;
  void on_clipboard_request(std::string_view selection, std::string_view data) override;
  void on_clipboard_query(std::string_view selection) override;
  void on_write_back(std::string_view bytes) override;

  void ensureTimer();
  void scheduleSnapshot();
  void updateWriteNotifier();
  void releaseProcess();
  void releaseNotifiers();
  void prepareTerminal(int rows, int cols);
  void watchChannel();
  void attachSerial();
  void spawnSsh();
  void resetRemoteModes();
  void printNotice(const std::string& text);
  const vtcore::Row* lineAt(std::uint64_t line) const;
  std::uint64_t firstScreenLine() const;
  std::shared_ptr<const Snapshot> buildSnapshot();
  void jumpToCurrentMatch();

  Session* session_ = nullptr;
  std::unique_ptr<vtcore::Terminal> term_;
  std::shared_ptr<pty::Channel> io_;         ///< Process or serial_ below.
  std::shared_ptr<pty::SerialPort> serial_;  ///< Set for serial sessions.
  std::optional<pty::Profile> ssh_command_;  ///< Set for ssh sessions.
  QTimer* reconnect_timer_ = nullptr;
  QTimer* flush_timer_ = nullptr;
  QSocketNotifier* read_notifier_ = nullptr;
  QSocketNotifier* write_notifier_ = nullptr;
  bool running_ = false;
  bool shutting_down_ = false;
  bool snapshot_pending_ = false;
  std::uint64_t sequence_ = 0;
  int scroll_offset_ = 0;
  Selection selection_;
  int osc52_policy_ = static_cast<int>(Session::Osc52Policy::WriteOnly);
  TerminalSettings terminal_settings_;
  std::vector<SearchMatch> search_matches_;
  int search_current_ = -1;
  shellint::ShellKind shell_kind_ = shellint::ShellKind::Other;
  std::string runtime_dir_;
  bool integrated_ = false;
  bool respect_user_env_ = true;
  std::optional<theme::Theme> theme_;
  std::uint64_t theme_serial_ = 0;
  struct CommandBlock {
    std::uint64_t start_line = 0;
    std::uint64_t end_line = 0;
    int exit_code = -1;
  };
  std::vector<std::uint64_t> prompt_start_lines_;
  std::vector<CommandBlock> command_blocks_;
  bool output_active_ = false;
  bool have_last_output_ = false;
  std::uint64_t output_start_line_ = 0;
  std::uint64_t output_end_line_ = 0;
};

// ---------------------------------------------------------------------------
// Lifecycle / PTY glue
// ---------------------------------------------------------------------------

void SessionWorker::shutdown() {
  if (shutting_down_) return;
  shutting_down_ = true;
  if (flush_timer_ != nullptr) flush_timer_->stop();
  if (term_) term_->set_observer(nullptr);
  releaseProcess();
  if (reconnect_timer_ != nullptr) reconnect_timer_->stop();
  serial_.reset();
  term_.reset();
  if (!runtime_dir_.empty()) {
    shellint::cleanup(runtime_dir_);
    runtime_dir_.clear();
  }
}

void SessionWorker::ensureTimer() {
  if (flush_timer_ != nullptr) return;
  flush_timer_ = new QTimer(this);
  flush_timer_->setSingleShot(true);
  flush_timer_->setInterval(4);
  connect(flush_timer_, &QTimer::timeout, this, &SessionWorker::produceSnapshot);
}

void SessionWorker::scheduleSnapshot() {
  ensureTimer();
  snapshot_pending_ = true;
  if (!flush_timer_->isActive()) flush_timer_->start();
}

void SessionWorker::updateWriteNotifier() {
  if (write_notifier_ == nullptr) return;
  write_notifier_->setEnabled(running_ && io_ && io_->has_pending_writes());
}

void SessionWorker::releaseNotifiers() {
  if (read_notifier_ != nullptr) {
    read_notifier_->setEnabled(false);
    read_notifier_->deleteLater();
    read_notifier_ = nullptr;
  }
  if (write_notifier_ != nullptr) {
    write_notifier_->setEnabled(false);
    write_notifier_->deleteLater();
    write_notifier_ = nullptr;
  }
}

void SessionWorker::releaseProcess() {
  releaseNotifiers();
  if (io_) {
    io_->set_data_handler(nullptr);
    io_->set_exit_handler(nullptr);
    io_.reset();
  }
  running_ = false;
}

void SessionWorker::applyTheme(theme::Theme theme, std::uint64_t serial, bool enabled,
                               bool respect_user_env) {
  theme_ = std::move(theme);
  theme_serial_ = serial;
  respect_user_env_ = respect_user_env;
  if (!runtime_dir_.empty() && integrated_ && enabled && theme_.has_value()) {
    (void)shellint::update_theme(runtime_dir_, shell_kind_, *theme_, theme_serial_,
                                 respect_user_env_);
  }
}

void SessionWorker::prepareTerminal(int rows, int cols) {
  if (flush_timer_ != nullptr) flush_timer_->stop();
  if (term_) term_->set_observer(nullptr);
  const std::size_t sb_limit = terminal_settings_.scrollback_lines > 0
                                   ? static_cast<std::size_t>(terminal_settings_.scrollback_lines)
                                   : std::size_t{0};
  term_ = std::make_unique<vtcore::Terminal>(vtcore::Terminal::Options{rows, cols, sb_limit});
  term_->set_observer(this);
  term_->set_cursor_shape(terminal_settings_.cursor_shape);
  term_->set_cursor_blink(terminal_settings_.cursor_blink);
  scroll_offset_ = 0;
  selection_ = Selection{};
  search_matches_.clear();
  search_current_ = -1;
  output_active_ = false;
  have_last_output_ = false;
  output_start_line_ = 0;
  output_end_line_ = 0;
  prompt_start_lines_.clear();
  command_blocks_.clear();
}

void SessionWorker::start(pty::Profile profile, int rows, int cols,
                          ShellIntegrationSettings settings) {
  shutting_down_ = false;
  releaseProcess();
  if (!runtime_dir_.empty()) {
    shellint::cleanup(runtime_dir_);
    runtime_dir_.clear();
  }
  integrated_ = false;
  respect_user_env_ = settings.respect_user_env;
  theme_ = settings.theme;
  theme_serial_ = settings.theme_serial;
  prepareTerminal(rows, cols);

  auto process = std::make_shared<pty::Process>();
  io_ = process;
  io_->set_data_handler([this](std::span<const std::byte> bytes) {
    if (term_ && !shutting_down_) {
      term_->feed(bytes);
      scheduleSnapshot();
    }
  });
  io_->set_exit_handler([this](const pty::ExitStatus& st) {
    running_ = false;
    if (read_notifier_ != nullptr) read_notifier_->setEnabled(false);
    if (write_notifier_ != nullptr) write_notifier_->setEnabled(false);
    emit exitOccurred(st.code, st.signal);
    scheduleSnapshot();
  });

  shellint::LaunchOptions launch_options;
  launch_options.enabled = settings.enabled;
  launch_options.respect_user_env = settings.respect_user_env;
  launch_options.theme_serial = settings.theme_serial;
  launch_options.session_key = "s" + std::to_string(++g_runtime_counter);
  const shellint::PreparedLaunch launch = shellint::prepare_launch(
      profile, settings.theme ? &*settings.theme : nullptr, launch_options);
  shell_kind_ = launch.shell_kind;
  integrated_ = launch.integrated;
  runtime_dir_ = launch.runtime_dir;

  std::string err;
  if (!process->spawn(launch.profile, rows, cols, &err)) {
    emit spawnFailed(QString::fromStdString(err));
    io_.reset();
    if (!runtime_dir_.empty()) {
      shellint::cleanup(runtime_dir_);
      runtime_dir_.clear();
    }
    return;
  }
  running_ = true;
  watchChannel();
  scheduleSnapshot();
}

void SessionWorker::watchChannel() {
  const int fd = io_->read_fd();
  read_notifier_ = new QSocketNotifier(fd, QSocketNotifier::Read, this);
  connect(read_notifier_, &QSocketNotifier::activated, this,
          [this](QSocketDescriptor, QSocketNotifier::Type) {
            if (auto io = io_) {  // keep alive across handlers
              io->on_readable();
              updateWriteNotifier();
            }
          });
  write_notifier_ = new QSocketNotifier(fd, QSocketNotifier::Write, this);
  connect(write_notifier_, &QSocketNotifier::activated, this,
          [this](QSocketDescriptor, QSocketNotifier::Type) {
            if (auto io = io_) {
              io->on_writable();
              updateWriteNotifier();
            }
          });
  write_notifier_->setEnabled(false);
}

void SessionWorker::printNotice(const std::string& text) {
  if (!term_) return;
  const std::string line =
      "\r\n\x1b[0;2m\xe2\x94\x80\xe2\x94\x80 " + text + " \xe2\x94\x80\xe2\x94\x80\x1b[0m\r\n";
  term_->feed(std::as_bytes(std::span(line)));
  scroll_offset_ = 0;
  scheduleSnapshot();
}

void SessionWorker::startSerial(std::shared_ptr<pty::SerialPort> port, int rows, int cols) {
  shutting_down_ = false;
  releaseProcess();
  prepareTerminal(rows, cols);
  serial_ = std::move(port);
  attachSerial();
}

void SessionWorker::attachSerial() {
  io_ = serial_;
  io_->set_data_handler([this](std::span<const std::byte> bytes) {
    if (term_ && !shutting_down_) {
      term_->feed(bytes);
      scheduleSnapshot();
    }
  });
  io_->set_exit_handler([this](const pty::ExitStatus&) {
    running_ = false;
    releaseNotifiers();
    const bool retry = serial_->config().auto_reconnect;
    printNotice(serial_->last_error() + (retry ? ", waiting to reconnect" : ""));
    if (retry) {
      if (reconnect_timer_ == nullptr) {
        reconnect_timer_ = new QTimer(this);
        reconnect_timer_->setInterval(1000);
        connect(reconnect_timer_, &QTimer::timeout, this, [this]() { reconnect(false); });
      }
      reconnect_timer_->start();
    }
    emit connectionChanged(false, retry);
  });
  running_ = true;
  watchChannel();
  scheduleSnapshot();
  emit connectionChanged(true, false);
}

void SessionWorker::startSsh(pty::Profile command, int rows, int cols) {
  shutting_down_ = false;
  releaseProcess();
  prepareTerminal(rows, cols);
  ssh_command_ = std::move(command);
  spawnSsh();
}

void SessionWorker::spawnSsh() {
  releaseProcess();
  auto process = std::make_shared<pty::Process>();
  io_ = process;
  io_->set_data_handler([this](std::span<const std::byte> bytes) {
    if (term_ && !shutting_down_) {
      term_->feed(bytes);
      scheduleSnapshot();
    }
  });
  io_->set_exit_handler([this](const pty::ExitStatus& st) {
    running_ = false;
    releaseNotifiers();
    resetRemoteModes();
    printNotice(st.exited() ? "ssh exited with code " + std::to_string(st.code)
                            : std::string("ssh was terminated"));
    emit exitOccurred(st.code, st.signal);
    emit connectionChanged(false, false);
  });
  // The terminal may have been resized since the first connection.
  std::string error;
  if (!process->spawn(*ssh_command_, term_->rows(), term_->cols(), &error)) {
    io_.reset();
    printNotice("could not start ssh: " + error);
    emit connectionChanged(false, false);
    return;
  }
  running_ = true;
  watchChannel();
  scheduleSnapshot();
  emit connectionChanged(true, false);
}

// A connection that drops cannot undo the modes the remote program set, so
// leave nothing behind that would garble the scrollback or the next login.
void SessionWorker::resetRemoteModes() {
  if (!term_) return;
  // CAN aborts a half-received escape sequence first.
  std::string reset =
      "\x18\x1b[0m\x1b[?1l\x1b[?25h\x1b[?1000l\x1b[?1002l\x1b[?1003l\x1b[?1006l\x1b[?2004l";
  if (term_->modes().alt_screen) reset += "\x1b[?1049l";
  reset +=
      "\x1b"
      "7\x1b[r\x1b"
      "8";
  term_->feed(std::as_bytes(std::span(reset)));
}

void SessionWorker::reconnect(bool report_failure) {
  if (running_) return;
  if (ssh_command_) {
    spawnSsh();
    return;
  }
  if (!serial_) return;
  std::string error;
  if (!serial_->open(serial_->config(), &error)) {
    if (report_failure) printNotice(error);
    return;
  }
  if (reconnect_timer_ != nullptr) reconnect_timer_->stop();
  printNotice("connected to " + serial_->config().device);
  attachSerial();
}

void SessionWorker::disconnectSerial() {
  if (ssh_command_) {
    // The exit handler reports the result.
    if (io_ && running_) io_->terminate(SIGHUP);
    return;
  }
  if (!serial_) return;
  const bool waiting = reconnect_timer_ != nullptr && reconnect_timer_->isActive();
  if (!running_ && !waiting) return;
  if (waiting) reconnect_timer_->stop();
  releaseNotifiers();
  serial_->close();
  running_ = false;
  printNotice("disconnected");
  emit connectionChanged(false, false);
}

void SessionWorker::toggleConnection() {
  if (running_ || (reconnect_timer_ != nullptr && reconnect_timer_->isActive())) {
    disconnectSerial();
  } else {
    reconnect(true);
  }
}

void SessionWorker::sendBreak() {
  if (serial_ && running_) serial_->send_break();
}

void SessionWorker::stop(int signal) {
  if (io_ && running_) io_->terminate(signal);
}

void SessionWorker::write(QByteArray data) {
  if (!io_ || !running_) return;
  const std::string_view view(data.constData(), static_cast<std::size_t>(data.size()));
  io_->write(view);
  if (serial_ && serial_->config().local_echo && term_) {
    std::string echo;
    for (const char c : view) {
      echo += c;
      if (c == '\r') echo += '\n';
    }
    term_->feed(std::as_bytes(std::span(echo)));
    scheduleSnapshot();
  }
  updateWriteNotifier();
  if (scroll_offset_ != 0) {
    scroll_offset_ = 0;
    scheduleSnapshot();
  }
}

void SessionWorker::resize(int rows, int cols) {
  if (!term_) return;
  rows = std::max(1, rows);
  cols = std::max(1, cols);
  term_->resize(rows, cols);
  if (io_ && running_) io_->resize(rows, cols);
  const int max_offset =
      term_->modes().alt_screen ? 0 : static_cast<int>(term_->scrollback().size());
  scroll_offset_ = std::clamp(scroll_offset_, 0, max_offset);
  scheduleSnapshot();
}

void SessionWorker::scrollBy(int lines) {
  if (!term_) return;
  const int max_offset =
      term_->modes().alt_screen ? 0 : static_cast<int>(term_->scrollback().size());
  const int next = std::clamp(scroll_offset_ + lines, 0, max_offset);
  if (next != scroll_offset_) {
    scroll_offset_ = next;
    scheduleSnapshot();
  }
}

void SessionWorker::scrollToBottom() {
  if (scroll_offset_ != 0) {
    scroll_offset_ = 0;
    scheduleSnapshot();
  }
}

// ---------------------------------------------------------------------------
// Observer callbacks
// ---------------------------------------------------------------------------

void SessionWorker::on_title_changed(std::string_view title, int osc) {
  (void)osc;
  emit titleUpdated(QString::fromUtf8(title.data(), static_cast<qsizetype>(title.size())));
}

void SessionWorker::on_bell() { emit bellRang(); }

void SessionWorker::on_cwd_changed(std::string_view cwd) {
  emit cwdUpdated(QString::fromUtf8(cwd.data(), static_cast<qsizetype>(cwd.size())));
}

void SessionWorker::on_prompt_mark(const vtcore::PromptMark& mark) {
  if (term_ && !term_->modes().alt_screen) {
    const std::uint64_t line =
        firstScreenLine() + static_cast<std::uint64_t>(std::max(0, term_->cursor().row));
    if (mark.kind == vtcore::PromptMark::Kind::PromptStart) {
      if (prompt_start_lines_.empty() || prompt_start_lines_.back() != line) {
        prompt_start_lines_.push_back(line);
        if (prompt_start_lines_.size() > 4000) {
          prompt_start_lines_.erase(prompt_start_lines_.begin(),
                                    prompt_start_lines_.begin() + 1000);
        }
      }
    } else if (mark.kind == vtcore::PromptMark::Kind::OutputStart) {
      output_active_ = true;
      output_start_line_ = line;
    } else if (mark.kind == vtcore::PromptMark::Kind::CommandEnd) {
      if (output_active_) {
        output_active_ = false;
        have_last_output_ = true;
        output_end_line_ = line;
        CommandBlock block;
        block.start_line = output_start_line_;
        block.end_line = std::max(output_start_line_, line);
        block.exit_code = mark.exit_code;
        command_blocks_.push_back(block);
        if (command_blocks_.size() > 2000) {
          command_blocks_.erase(command_blocks_.begin(), command_blocks_.begin() + 500);
        }
      }
    }
  }
  emit promptMarked(static_cast<int>(mark.kind), mark.exit_code);
}

void SessionWorker::on_clipboard_request(std::string_view selection, std::string_view data) {
  if (osc52_policy_ == static_cast<int>(Session::Osc52Policy::Off)) return;
  constexpr std::size_t kMaxOsc52Bytes = 1024 * 1024;  // a remote host must not flood the clipboard
  if (data.size() > kMaxOsc52Bytes) return;
  const QString sel =
      QString::fromLatin1(selection.data(), static_cast<qsizetype>(selection.size()));
  const QString text = QString::fromUtf8(data.data(), static_cast<qsizetype>(data.size()));
  emit clipboardSetRequested(sel.isEmpty() ? QStringLiteral("c") : sel, text);
}

void SessionWorker::on_clipboard_query(std::string_view selection) {
  if (osc52_policy_ != static_cast<int>(Session::Osc52Policy::ReadWrite)) return;
  emit clipboardQueryRequested(
      QString::fromLatin1(selection.data(), static_cast<qsizetype>(selection.size())));
}

void SessionWorker::on_write_back(std::string_view bytes) {
  if (io_ && running_) {
    io_->write(bytes);
    updateWriteNotifier();
  }
}

void SessionWorker::setOsc52Policy(int policy) { osc52_policy_ = policy; }

void SessionWorker::applyTerminalSettings(TerminalSettings settings) {
  terminal_settings_ = settings;
  if (term_ == nullptr) return;
  term_->set_scrollback_limit(settings.scrollback_lines > 0
                                  ? static_cast<std::size_t>(settings.scrollback_lines)
                                  : std::size_t{0});
  term_->set_cursor_shape(settings.cursor_shape);
  term_->set_cursor_blink(settings.cursor_blink);
  scheduleSnapshot();
}

void SessionWorker::clipboardReply(QString selection, QString text) {
  if (!io_ || !running_) return;
  const QByteArray utf8 = text.toUtf8();
  const std::string b64 =
      base64_encode(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
  std::string reply = "\x1b]52;";
  reply += selection.toStdString();
  reply += ';';
  reply += b64;
  reply += "\x1b\\";
  io_->write(std::string_view(reply));
  updateWriteNotifier();
}

void SessionWorker::applyThemePalette(const std::vector<vtcore::Rgb>& palette16) {
  (void)palette16;  // hooked up by the theme layer in M5
}

// ---------------------------------------------------------------------------
// Snapshot building
// ---------------------------------------------------------------------------

std::uint64_t SessionWorker::firstScreenLine() const {
  if (!term_) return 0;
  return term_->scrollback().first_line() + term_->scrollback().size();
}

const vtcore::Row* SessionWorker::lineAt(std::uint64_t line) const {
  if (!term_) return nullptr;
  const std::uint64_t first_screen = firstScreenLine();
  if (line >= first_screen) {
    const std::uint64_t sr = line - first_screen;
    if (sr < static_cast<std::uint64_t>(term_->grid().rows())) {
      return &term_->grid().row(static_cast<int>(sr));
    }
    return nullptr;
  }
  const auto& sb = term_->scrollback();
  if (sb.size() == 0 || line < sb.first_line()) return nullptr;
  const std::uint64_t idx = line - sb.first_line();
  if (idx >= sb.size()) return nullptr;
  return &sb.at(static_cast<std::size_t>(idx));
}

std::shared_ptr<const Snapshot> SessionWorker::buildSnapshot() {
  auto snap = std::make_shared<Snapshot>();
  snap->sequence = ++sequence_;
  if (!term_) return snap;

  const int rows = term_->rows();
  const int cols = term_->cols();
  snap->rows = rows;
  snap->cols = cols;
  snap->title = term_->title();
  snap->cursor = term_->cursor();
  snap->modes = term_->modes();
  snap->cursor_shape = term_->cursor_shape();
  snap->cursor_blink = term_->cursor_blink();

  const auto& sb = term_->scrollback();
  snap->scrollback_lines = sb.size();
  const std::uint64_t first_screen = firstScreenLine();
  snap->first_screen_line = first_screen;

  if (term_->modes().alt_screen) scroll_offset_ = 0;
  scroll_offset_ = std::clamp(scroll_offset_, 0, static_cast<int>(sb.size()));
  const int offset = scroll_offset_;
  snap->scroll_offset = offset;
  snap->first_view_line = first_screen - static_cast<std::uint64_t>(offset);

  snap->view.reserve(static_cast<std::size_t>(rows));
  for (int r = 0; r < rows; ++r) {
    const std::uint64_t line = snap->first_view_line + static_cast<std::uint64_t>(r);
    const vtcore::Row* src = lineAt(line);
    vtcore::Row out = vtcore::Row::blank(cols);
    if (src != nullptr) {
      const std::size_t n = std::min(out.cells.size(), src->cells.size());
      for (std::size_t c = 0; c < n; ++c) {
        out.cells[c] = src->cells[c];
        const std::uint16_t link = out.cells[c].link;
        if (link != 0 && !snap->links.contains(link)) {
          snap->links.emplace(link, term_->link_uri(link));
        }
      }
      out.wrapped = src->wrapped;
    }
    out.dirty = false;
    snap->view.push_back(std::move(out));
  }

  // Selection highlight spans.
  if (selection_.active) {
    const auto ranges =
        selection_ranges(selection_, cols, [this](std::uint64_t line) { return lineAt(line); });
    for (const auto& span : selection_view_spans(ranges, snap->first_view_line, rows)) {
      snap->selection.push_back({span.row, span.start_col, span.end_col, span.block, false});
    }
  }

  // Search highlight spans.
  snap->search_total = static_cast<int>(search_matches_.size());
  snap->search_current = search_current_;
  for (std::size_t i = 0; i < search_matches_.size(); ++i) {
    const auto& m = search_matches_[i];
    if (m.line < snap->first_view_line) continue;
    const std::uint64_t off = m.line - snap->first_view_line;
    if (off >= static_cast<std::uint64_t>(rows)) continue;
    snap->search_spans.push_back({static_cast<int>(off), m.start_col, m.end_col, false,
                                  static_cast<int>(i) == search_current_});
  }

  // Prompt-mark UI: gutter spans for command output blocks, clipped to the
  // viewport. Suppressed in the alternate screen: prompt/command-block line
  // ids belong to the main-screen shell history, and mapping them onto an
  // alt-screen TUI (opencode, htop, ...) would scatter bars at meaningless
  // rows. (Full-width separator lines at prompt rows were removed entirely:
  // drawn at the row top they struck through glyph tops and cluttered TUIs.)
  if (!snap->modes.alt_screen) {
    const std::uint64_t first_view = snap->first_view_line;
    const std::uint64_t last_view = first_view + static_cast<std::uint64_t>(rows) - 1;
    for (const auto& block : command_blocks_) {
      if (block.end_line < first_view || block.start_line > last_view) continue;
      const std::uint64_t from = std::max(block.start_line, first_view);
      const std::uint64_t to = std::min(block.end_line, last_view);
      PromptGutterSpan span;
      span.start_row = static_cast<int>(from - first_view);
      span.end_row = static_cast<int>(to - first_view);
      span.exit_code = block.exit_code;
      snap->prompt_gutters.push_back(span);
    }
  }
  return snap;
}

void SessionWorker::produceSnapshot() {
  snapshot_pending_ = false;
  if (!term_ || shutting_down_) return;
  auto snap = buildSnapshot();
  std::shared_ptr<const Snapshot> const_snap = std::move(snap);
  if (session_ != nullptr) {
    QMetaObject::invokeMethod(
        session_, [s = session_, const_snap]() { s->applySnapshot(const_snap); },
        Qt::QueuedConnection);
  }
}

// ---------------------------------------------------------------------------
// Selection & search
// ---------------------------------------------------------------------------

void SessionWorker::setSelection(SelectionMode mode, std::uint64_t anchor_line, int anchor_col,
                                 std::uint64_t extent_line, int extent_col) {
  selection_.active = true;
  selection_.mode = mode;
  selection_.anchor = {anchor_line, anchor_col};
  selection_.extent = {extent_line, extent_col};
  scheduleSnapshot();
}

void SessionWorker::clearSelection() {
  if (!selection_.active) return;
  selection_.active = false;
  scheduleSnapshot();
}

void SessionWorker::copySelection() {
  if (!term_ || !selection_.active) return;
  const std::string text = extract_selection_text(
      selection_, term_->cols(), [this](std::uint64_t line) { return lineAt(line); });
  emit textCopied(QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())));
}

void SessionWorker::copyLastOutput() {
  if (!term_ || !have_last_output_) return;
  const int cols = term_->cols();
  std::vector<std::string> lines;
  const std::uint64_t first = std::min(output_start_line_, output_end_line_);
  const std::uint64_t last = std::max(output_start_line_, output_end_line_);
  for (std::uint64_t line = first; line <= last; ++line) {
    const vtcore::Row* row = lineAt(line);
    if (row != nullptr) {
      lines.push_back(row_text_range(*row, 0, cols));
    } else {
      lines.push_back(std::string());
    }
    if (line == last) break;
  }
  while (!lines.empty() && lines.back().empty()) lines.pop_back();
  std::string text;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (i != 0) text.push_back('\n');
    text += lines[i];
  }
  emit textCopied(QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())));
}

void SessionWorker::search(QString pattern, bool regex, bool case_sensitive) {
  search_matches_.clear();
  search_current_ = -1;
  if (term_ && !pattern.isEmpty()) {
    const auto& sb = term_->scrollback();
    std::vector<const vtcore::Row*> rows;
    rows.reserve(sb.size() + static_cast<std::size_t>(term_->grid().rows()));
    for (std::size_t i = 0; i < sb.size(); ++i) rows.push_back(&sb.at(i));
    const std::uint64_t first_screen = firstScreenLine();
    for (int r = 0; r < term_->grid().rows(); ++r) {
      rows.push_back(&term_->grid().row(r));
    }
    const QByteArray utf8 = pattern.toUtf8();
    SearchOptions opts;
    opts.regex = regex;
    opts.case_sensitive = case_sensitive;
    search_matches_ = search_rows(
        rows, first_screen - static_cast<std::uint64_t>(sb.size()),
        std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())), opts);
    if (!search_matches_.empty()) search_current_ = 0;
  }
  jumpToCurrentMatch();
  scheduleSnapshot();
  emit searchChanged(static_cast<int>(search_matches_.size()), search_current_);
}

void SessionWorker::jumpToCurrentMatch() {
  if (!term_ || search_current_ < 0 ||
      search_current_ >= static_cast<int>(search_matches_.size())) {
    return;
  }
  const std::uint64_t line = search_matches_[static_cast<std::size_t>(search_current_)].line;
  const std::uint64_t first_screen = firstScreenLine();
  if (line < first_screen) {
    scroll_offset_ = std::clamp(static_cast<int>(first_screen - line), 0,
                                static_cast<int>(term_->scrollback().size()));
  } else {
    scroll_offset_ = 0;
  }
}

void SessionWorker::searchStep(int direction) {
  if (search_matches_.empty()) return;
  const int n = static_cast<int>(search_matches_.size());
  search_current_ = ((search_current_ + direction) % n + n) % n;
  jumpToCurrentMatch();
  scheduleSnapshot();
  emit searchChanged(n, search_current_);
}

void SessionWorker::clearSearch() {
  if (search_matches_.empty() && search_current_ < 0) return;
  search_matches_.clear();
  search_current_ = -1;
  scheduleSnapshot();
  emit searchChanged(0, -1);
}

void SessionWorker::jumpToPrompt(int direction) {
  if (!term_ || direction == 0) return;
  const std::uint64_t first_screen = firstScreenLine();
  const std::uint64_t first_retained = term_->scrollback().first_line();
  const std::uint64_t current_top = first_screen >= static_cast<std::uint64_t>(scroll_offset_)
                                        ? first_screen - static_cast<std::uint64_t>(scroll_offset_)
                                        : 0;
  bool found = false;
  std::uint64_t target = 0;
  if (direction < 0) {
    for (auto it = prompt_start_lines_.rbegin(); it != prompt_start_lines_.rend(); ++it) {
      if (*it >= first_retained && *it < current_top) {
        target = *it;
        found = true;
        break;
      }
    }
    if (!found) return;  // already at/above the first prompt
  } else {
    for (const std::uint64_t line : prompt_start_lines_) {
      if (line >= first_retained && line > current_top) {
        target = line;
        found = true;
        break;
      }
    }
    if (!found) {
      // No later prompt mark: return to the live bottom if scrolled up.
      if (scroll_offset_ != 0) {
        scroll_offset_ = 0;
        scheduleSnapshot();
      }
      return;
    }
  }
  const int new_offset = target >= first_screen
                             ? 0
                             : static_cast<int>(std::min<std::uint64_t>(
                                   first_screen - target, term_->scrollback().size()));
  if (new_offset != scroll_offset_) {
    scroll_offset_ = new_offset;
    scheduleSnapshot();
  }
}

// ===========================================================================
// Session facade (GUI thread)
// ===========================================================================

Session::Session(QObject* parent) : QObject(parent) {
  thread_ = new QThread(this);
  worker_ = new SessionWorker(this);
  worker_->moveToThread(thread_);
  connect(thread_, &QThread::finished, worker_, &QObject::deleteLater);

  connect(
      worker_, &SessionWorker::titleUpdated, this,
      [this](const QString& title) {
        if (title_ == title) return;
        title_ = title;
        emit titleChanged();
      },
      Qt::QueuedConnection);
  connect(
      worker_, &SessionWorker::cwdUpdated, this,
      [this](const QString& cwd) {
        // A server can claim any directory; never act on or store it.
        if (ssh_ || cwd_ == cwd) return;
        cwd_ = cwd;
        emit cwdChanged();
      },
      Qt::QueuedConnection);
  connect(worker_, &SessionWorker::bellRang, this, [this]() { emit bell(); }, Qt::QueuedConnection);
  connect(
      worker_, &SessionWorker::spawnFailed, this,
      [this](const QString& error) {
        running_ = false;
        emit runningChanged();
        emit startFailed(error);
      },
      Qt::QueuedConnection);
  connect(
      worker_, &SessionWorker::exitOccurred, this,
      [this](int code, int signal) {
        running_ = false;
        emit runningChanged();
        emit exited(code, signal);
      },
      Qt::QueuedConnection);
  connect(
      worker_, &SessionWorker::connectionChanged, this,
      [this](bool connected, bool waiting) {
        running_ = connected;
        waiting_ = waiting;
        emit runningChanged();
      },
      Qt::QueuedConnection);
  connect(
      worker_, &SessionWorker::textCopied, this,
      [this](const QString& text) {
        last_copied_text_ = text;
        set_system_clipboard(QStringLiteral("c"), text);
        emit selectionCopied(text);
        emit textCopied(text);
      },
      Qt::QueuedConnection);
  connect(
      worker_, &SessionWorker::clipboardSetRequested, this,
      [this](const QString& selection, const QString& text) {
        last_copied_text_ = text;
        set_system_clipboard(selection, text);
        emit clipboardWritten(selection, text);
      },
      Qt::QueuedConnection);
  connect(
      worker_, &SessionWorker::clipboardQueryRequested, this,
      [this](const QString& selection) {
        const QString text = get_system_clipboard(selection);
        SessionWorker* w = worker_;
        if (w == nullptr) return;
        QMetaObject::invokeMethod(
            w, [w, selection, text]() { w->clipboardReply(selection, text); },
            Qt::QueuedConnection);
      },
      Qt::QueuedConnection);
  connect(
      worker_, &SessionWorker::searchChanged, this,
      [this](int total, int current) {
        search_total_ = total;
        search_current_ = current;
        emit searchStateChanged();
        emit searchResultsChanged(total, current);
      },
      Qt::QueuedConnection);
  connect(
      worker_, &SessionWorker::promptMarked, this,
      [this](int kind, int exit_code) { emit promptMark(kind, exit_code); }, Qt::QueuedConnection);

  thread_->start();
}

Session::~Session() {
  if (thread_ != nullptr && thread_->isRunning()) {
    SessionWorker* w = worker_;
    if (w != nullptr) {
      QMetaObject::invokeMethod(w, [w]() { w->shutdown(); }, Qt::BlockingQueuedConnection);
    }
    thread_->quit();
    thread_->wait();
  }
  worker_ = nullptr;
}

void Session::applySnapshot(std::shared_ptr<const Snapshot> snapshot) {
  if (!snapshot) return;
  snapshot_ = std::move(snapshot);
  bool size_changed = false;
  if (rows_ != snapshot_->rows) {
    rows_ = snapshot_->rows;
    size_changed = true;
  }
  if (cols_ != snapshot_->cols) {
    cols_ = snapshot_->cols;
    size_changed = true;
  }
  if (size_changed) emit sizeChanged();
  emit snapshotReady();
}

void Session::start(const pty::Profile& profile, int rows, int cols) {
  const std::string shell_path = profile.shell.empty() ? pty::default_shell() : profile.shell;
  shell_name_ = QFileInfo(QString::fromStdString(shell_path)).fileName();
  running_ = true;
  emit runningChanged();
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  const ShellIntegrationSettings settings = integration_;
  QMetaObject::invokeMethod(
      w, [w, profile, rows, cols, settings]() { w->start(profile, rows, cols, settings); },
      Qt::QueuedConnection);
}

void Session::startSerial(std::shared_ptr<pty::SerialPort> port, int rows, int cols) {
  if (!port) return;
  const pty::SerialConfig& config = port->config();
  const QString device = QString::fromStdString(config.device);
  serial_ = true;
  shell_name_ = QFileInfo(device).fileName();
  serial_summary_ =
      device + QStringLiteral(" \u00b7 ") + QString::fromStdString(config.line_summary());
  running_ = true;
  emit runningChanged();
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(
      w, [w, port, rows, cols]() { w->startSerial(port, rows, cols); }, Qt::QueuedConnection);
}

void Session::startSsh(const SshProfile& connection, const QString& ssh_path, int rows, int cols) {
  ssh_ = true;
  shell_name_ = connection.name.isEmpty() ? connection.host : connection.name;
  ssh_summary_ = connection.target();
  agent_forwarded_ = !connection.from_config && connection.forward_agent;
  osc52_limit_ = connection.remote_clipboard ? Osc52Policy::WriteOnly : Osc52Policy::Off;
  setOsc52Policy(osc52_limit_);
  running_ = true;
  emit runningChanged();
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  pty::Profile command = ssh_launch(connection, ssh_path);
  QMetaObject::invokeMethod(
      w, [w, command, rows, cols]() { w->startSsh(command, rows, cols); }, Qt::QueuedConnection);
}

void Session::reconnect() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w]() { w->reconnect(true); }, Qt::QueuedConnection);
}

void Session::disconnectSerial() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w]() { w->disconnectSerial(); }, Qt::QueuedConnection);
}

void Session::toggleConnection() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w]() { w->toggleConnection(); }, Qt::QueuedConnection);
}

void Session::sendBreak() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w]() { w->sendBreak(); }, Qt::QueuedConnection);
}

void Session::setShellIntegration(const ShellIntegrationSettings& settings) {
  integration_ = settings;
}

void Session::setTheme(const theme::Theme& theme, std::uint64_t serial) {
  integration_.theme = theme;
  integration_.theme_serial = serial;
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  const bool enabled = integration_.enabled;
  const bool respect = integration_.respect_user_env;
  QMetaObject::invokeMethod(
      w, [w, theme, serial, enabled, respect]() { w->applyTheme(theme, serial, enabled, respect); },
      Qt::QueuedConnection);
}

void Session::stop(int signal) {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w, signal]() { w->stop(signal); }, Qt::QueuedConnection);
}

void Session::write(const QByteArray& data) {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w, data]() { w->write(data); }, Qt::QueuedConnection);
}

QByteArray Session::pastePayload(const QString& text) const {
  const bool bracketed = snapshot_ && snapshot_->modes.bracketed_paste;
  const QByteArray utf8 = text.toUtf8();
  const std::string wrapped = vtcore::wrap_bracketed_paste(
      std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())), bracketed);
  return QByteArray(wrapped.data(), static_cast<qsizetype>(wrapped.size()));
}

QByteArray Session::paste(const QString& text) {
  const QByteArray payload = pastePayload(text);
  write(payload);
  return payload;
}

void Session::pasteFromText(const QString& text) { (void)paste(text); }

void Session::resize(int rows, int cols) {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w, rows, cols]() { w->resize(rows, cols); }, Qt::QueuedConnection);
}

void Session::scrollBy(int lines) {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w, lines]() { w->scrollBy(lines); }, Qt::QueuedConnection);
}

void Session::scrollToBottom() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w]() { w->scrollToBottom(); }, Qt::QueuedConnection);
}

void Session::setSelection(SelectionMode mode, std::uint64_t anchor_line, int anchor_col,
                           std::uint64_t extent_line, int extent_col) {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(
      w,
      [w, mode, anchor_line, anchor_col, extent_line, extent_col]() {
        w->setSelection(mode, anchor_line, anchor_col, extent_line, extent_col);
      },
      Qt::QueuedConnection);
}

void Session::clearSelection() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w]() { w->clearSelection(); }, Qt::QueuedConnection);
}

void Session::copySelection() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w]() { w->copySelection(); }, Qt::QueuedConnection);
}

void Session::copyLastOutput() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w]() { w->copyLastOutput(); }, Qt::QueuedConnection);
}

void Session::search(const QString& pattern, bool regex, bool case_sensitive) {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(
      w, [w, pattern, regex, case_sensitive]() { w->search(pattern, regex, case_sensitive); },
      Qt::QueuedConnection);
}

void Session::searchNext() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w]() { w->searchStep(1); }, Qt::QueuedConnection);
}

void Session::searchPrevious() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w]() { w->searchStep(-1); }, Qt::QueuedConnection);
}

void Session::clearSearch() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(w, [w]() { w->clearSearch(); }, Qt::QueuedConnection);
}

void Session::jumpToPrompt(int direction) {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(
      w, [w, direction]() { w->jumpToPrompt(direction); }, Qt::QueuedConnection);
}

void Session::setTerminalSettings(const TerminalSettings& settings) {
  terminal_settings_ = settings;
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  QMetaObject::invokeMethod(
      w, [w, settings]() { w->applyTerminalSettings(settings); }, Qt::QueuedConnection);
}

void Session::queueOsc52Policy() {
  SessionWorker* w = worker_;
  if (w == nullptr) return;
  const int policy = static_cast<int>(osc52_policy_);
  QMetaObject::invokeMethod(w, [w, policy]() { w->setOsc52Policy(policy); }, Qt::QueuedConnection);
}

}  // namespace prism::session

#include "session.moc"

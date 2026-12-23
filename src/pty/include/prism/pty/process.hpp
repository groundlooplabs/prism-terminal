// SPDX-License-Identifier: MIT
// Prism pty — process spawn, pseudo-terminal IO, resize, lifecycle.
//
// Frozen interface (PLAN.md §1, M0/T0.2). Qt-free core; the QObject wrapper
// (QSocketNotifier glue) lives in src/session. Implementation: M1/T1.6.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace prism::pty {

/// How to launch a shell/process. Profiles (PLAN.md T4.2) map onto this.
struct Profile {
  /// Executable path. Empty means "detect default shell" ($SHELL, passwd, /bin/sh).
  std::string shell;
  std::vector<std::string> args;
  /// Environment entries added/overridden after inheriting the parent env.
  std::vector<std::pair<std::string, std::string>> env;
  /// Working directory; empty inherits the parent's cwd.
  std::string cwd;
  /// Start as a login shell (argv[0] prefixed with '-').
  bool login_shell = false;
  std::string term = "xterm-256color";
};

/// Result of process termination.
struct ExitStatus {
  int code = -1;    ///< Exit code when exited normally.
  int signal = 0;   ///< Terminating signal, or 0.
  bool exited() const noexcept { return code >= 0; }
};

/// Detect the user's default shell: $SHELL, passwd entry, /etc/shells entries
/// (first executable), then /bin/sh.
std::string default_shell();

/// Shells listed in /etc/shells that exist and are executable (in file order).
std::vector<std::string> available_shells();

/// A child process attached to a pseudo-terminal.
///
/// Single-threaded usage: call spawn() from the owner thread, then drive the
/// read side either through an event loop watching read_fd() (calling
/// on_readable() / on_writable()) or from a dedicated worker thread.
class Process {
 public:
  using DataHandler = std::function<void(std::span<const std::byte>)>;
  using ExitHandler = std::function<void(const ExitStatus&)>;

  Process();
  ~Process();
  Process(Process&&) noexcept;
  Process& operator=(Process&&) noexcept;
  Process(const Process&) = delete;
  Process& operator=(const Process&) = delete;

  /// Fork the process on a new pty of `rows` x `cols`. Returns false and sets
  /// *error on failure. Handlers should be installed before spawn().
  bool spawn(const Profile& profile, int rows, int cols, std::string* error = nullptr);

  /// Queue bytes to the child's stdin. Non-blocking: data that cannot be
  /// written immediately is buffered until the fd is writable.
  void write(std::span<const std::byte> bytes);
  void write(std::string_view bytes) {
    write(std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()),
                                     bytes.size()));
  }

  /// True while buffered output is waiting for the pty to become writable
  /// (watch for writability only when this is true).
  bool has_pending_writes() const noexcept;

  /// Update the pty window size (TIOCSWINSZ + SIGWINCH to the foreground group).
  void resize(int rows, int cols);

  /// Drain currently available output (non-blocking), invoke DataHandler, and
  /// reap the child if it has exited (invoking ExitHandler once).
  void on_readable();
  /// Flush pending writes when the pty becomes writable.
  void on_writable();
  /// Send a signal to the child's process group.
  void terminate(int signal = 15);
  /// Blocking wait/reap. Safe to call after on_readable() reported exit.
  void wait();

  bool is_running() const noexcept;
  int pid() const noexcept;
  /// Master side of the pty, for QSocketNotifier/watchers. -1 when closed.
  int read_fd() const noexcept;

  void set_data_handler(DataHandler handler);
  void set_exit_handler(ExitHandler handler);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace prism::pty

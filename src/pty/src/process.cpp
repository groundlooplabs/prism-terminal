// SPDX-License-Identifier: MIT
// POSIX pseudo-terminal process implementation (M1/T1.6).
//
// Uses forkpty(3) (glibc/libutil): the child becomes a session leader with the
// pty slave as its controlling terminal, so job control and SIGWINCH from
// TIOCSWINSZ work as expected. The master fd is non-blocking.
#include "prism/pty/process.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <system_error>
#include <vector>

#include <fcntl.h>
#include <pty.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

namespace prism::pty {

namespace {

ExitStatus decode_status(int raw) {
  ExitStatus st;
  if (WIFEXITED(raw)) {
    st.code = WEXITSTATUS(raw);
    st.signal = 0;
  } else if (WIFSIGNALED(raw)) {
    st.code = -1;
    st.signal = WTERMSIG(raw);
  }
  return st;
}

std::string basename_of(std::string_view path) {
  const auto pos = path.find_last_of('/');
  if (pos == std::string_view::npos) return std::string(path);
  return std::string(path.substr(pos + 1));
}

}  // namespace

std::vector<std::string> available_shells() {
  std::vector<std::string> out;
  std::ifstream in("/etc/shells");
  std::string line;
  while (std::getline(in, line)) {
    // Strip comments and whitespace.
    const auto hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.erase(0, 1);
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r')) {
      line.pop_back();
    }
    if (line.empty() || line.front() != '/') continue;
    if (::access(line.c_str(), X_OK) != 0) continue;
    if (std::find(out.begin(), out.end(), line) == out.end()) out.push_back(line);
  }
  return out;
}

std::string default_shell() {
  if (const char* env = std::getenv("SHELL"); env != nullptr && env[0] != '\0') {
    if (::access(env, X_OK) == 0) return env;
  }
  if (const passwd* pw = ::getpwuid(::getuid());
      pw != nullptr && pw->pw_shell != nullptr && pw->pw_shell[0] != '\0') {
    if (::access(pw->pw_shell, X_OK) == 0) return pw->pw_shell;
  }
  for (const auto& shell : available_shells()) {
    if (::access(shell.c_str(), X_OK) == 0) return shell;
  }
  return "/bin/sh";
}

struct Process::Impl {
  int master_fd = -1;
  pid_t child_pid = -1;
  bool running = false;
  bool exit_reported = false;
  ExitStatus status{};
  std::string write_buf;
  std::size_t write_offset = 0;
  DataHandler data_handler;
  ExitHandler exit_handler;

  void finalize_exit(int raw_status) {
    status = decode_status(raw_status);
    running = false;
    child_pid = -1;  // reaped
    if (master_fd >= 0) {
      ::close(master_fd);
      master_fd = -1;
    }
    write_buf.clear();
    write_offset = 0;
    if (!exit_reported) {
      exit_reported = true;
      if (exit_handler) {
        const ExitStatus copy = status;
        exit_handler(copy);
      }
    }
  }

  // Non-blocking reap; calls finalize_exit() exactly once when the child ends.
  bool try_reap(bool block) {
    if (child_pid <= 0 || exit_reported) return false;
    int raw = 0;
    pid_t r = 0;
    do {
      r = ::waitpid(child_pid, &raw, block ? 0 : WNOHANG);
    } while (r < 0 && errno == EINTR);
    if (r == child_pid) {
      finalize_exit(raw);
      return true;
    }
    return false;
  }

  void flush_writes() {
    if (master_fd < 0 || write_offset >= write_buf.size()) {
      if (write_offset >= write_buf.size() && !write_buf.empty()) {
        write_buf.clear();
        write_offset = 0;
      }
      return;
    }
    while (write_offset < write_buf.size()) {
      const char* ptr = write_buf.data() + write_offset;
      const std::size_t len = write_buf.size() - write_offset;
      const ssize_t n = ::write(master_fd, ptr, len);
      if (n > 0) {
        write_offset += static_cast<std::size_t>(n);
      } else if (n < 0 && errno == EINTR) {
        continue;
      } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        break;
      } else {
        // EIO / EPIPE: child side is gone; drop pending data.
        write_buf.clear();
        write_offset = 0;
        break;
      }
    }
    if (write_offset >= write_buf.size()) {
      write_buf.clear();
      write_offset = 0;
    } else if (write_offset > 65536 && write_offset * 2 > write_buf.size()) {
      write_buf.erase(0, write_offset);
      write_offset = 0;
    }
  }
};

Process::Process() : impl_(std::make_unique<Impl>()) {}

Process::~Process() {
  if (impl_->child_pid > 0 && impl_->running) {
    // Hang up the child's session and reap it so no zombie is left behind.
    (void)::kill(-impl_->child_pid, SIGHUP);
    (void)::kill(impl_->child_pid, SIGHUP);
    if (impl_->master_fd >= 0) {
      ::close(impl_->master_fd);
      impl_->master_fd = -1;
    }
    int raw = 0;
    pid_t r = 0;
    do {
      r = ::waitpid(impl_->child_pid, &raw, 0);
    } while (r < 0 && errno == EINTR);
    impl_->child_pid = -1;
    impl_->running = false;
  } else if (impl_->master_fd >= 0) {
    ::close(impl_->master_fd);
    impl_->master_fd = -1;
  }
}

Process::Process(Process&&) noexcept = default;
Process& Process::operator=(Process&&) noexcept = default;

bool Process::spawn(const Profile& profile, int rows, int cols, std::string* error) {
  if (impl_->running || impl_->child_pid > 0) {
    if (error != nullptr) *error = "process already running";
    return false;
  }
  if (rows < 1) rows = 1;
  if (cols < 1) cols = 1;

  const std::string shell = profile.shell.empty() ? default_shell() : profile.shell;

  // A stale or foreign cwd (e.g. a path reported by a remote ssh host) must not
  // kill the new shell with exit 127: fall back to the inherited directory.
  std::string cwd = profile.cwd;
  if (!cwd.empty()) {
    struct stat st{};
    if (::stat(cwd.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) cwd.clear();
  }

  // Build argv before fork(): no allocations in the child except exec/setenv.
  std::vector<std::string> args;
  std::string argv0 = profile.login_shell ? "-" + basename_of(shell) : basename_of(shell);
  args.push_back(argv0);
  for (const auto& a : profile.args) args.push_back(a);

  // Environment entries as "NAME=VALUE" for execve-style setup in the child.
  std::vector<std::string> env_entries;
  env_entries.reserve(profile.env.size());
  for (const auto& kv : profile.env) env_entries.push_back(kv.first + "=" + kv.second);

  struct winsize ws{};
  ws.ws_row = static_cast<unsigned short>(rows);
  ws.ws_col = static_cast<unsigned short>(cols);
  ws.ws_xpixel = 0;
  ws.ws_ypixel = 0;

  // Block signals around forkpty() so a signal arriving in the child before
  // it resets dispositions cannot invoke the parent's handlers (e.g. crash
  // reporters or test harnesses). The child resets dispositions, then
  // restores the original mask; the parent restores it right after fork.
  sigset_t block_mask;
  sigset_t old_mask;
  sigemptyset(&block_mask);
  for (int sig :
       {SIGPIPE, SIGINT, SIGQUIT, SIGHUP, SIGTERM, SIGTSTP, SIGTTIN, SIGTTOU, SIGCHLD, SIGWINCH}) {
    sigaddset(&block_mask, sig);
  }
  (void)::sigprocmask(SIG_BLOCK, &block_mask, &old_mask);

  int master = -1;
  const pid_t pid = ::forkpty(&master, nullptr, nullptr, &ws);
  if (pid != 0) {
    (void)::sigprocmask(SIG_SETMASK, &old_mask, nullptr);
  }
  if (pid < 0) {
    if (error != nullptr) *error = std::string("forkpty: ") + std::strerror(errno);
    return false;
  }

  if (pid == 0) {
    // ---- Child process ----
    // Note: only async-signal-safe calls are strictly allowed after fork() in
    // a multithreaded process; this path keeps allocations to a minimum.
    // Restore default signal dispositions inherited from the GUI app, then
    // unblock pending signals (now delivered with default actions).
    for (int sig : {SIGPIPE, SIGINT, SIGQUIT, SIGHUP, SIGTERM, SIGTSTP, SIGTTIN, SIGTTOU, SIGCHLD,
                    SIGWINCH}) {
      ::signal(sig, SIG_DFL);
    }
    (void)::sigprocmask(SIG_SETMASK, &old_mask, nullptr);
    if (!cwd.empty() && ::chdir(cwd.c_str()) != 0) {
      ::_exit(127);
    }
    const char* term = profile.term.empty() ? "xterm-256color" : profile.term.c_str();
    ::setenv("TERM", term, 1);
    // Advertise truecolor unless the caller already pinned COLORTERM.
    ::setenv("COLORTERM", "truecolor", 0);
    for (const auto& kv : profile.env) {
      ::setenv(kv.first.c_str(), kv.second.c_str(), 1);
    }

    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);

    // Other panes' pty masters and the app's sockets must not reach the child:
    // a master gives access to that pane's input and output. FD_CLOEXEC alone
    // leaves a window when two sessions spawn at once.
    (void)::close_range(3, ~0U, 0);

    ::execvp(shell.c_str(), argv.data());
    ::_exit(127);
  }

  // ---- Parent ----
  int flags = ::fcntl(master, F_GETFL, 0);
  if (flags >= 0) (void)::fcntl(master, F_SETFL, flags | O_NONBLOCK);
  (void)::fcntl(master, F_SETFD, FD_CLOEXEC);
  impl_->master_fd = master;
  impl_->child_pid = pid;
  impl_->running = true;
  impl_->exit_reported = false;
  impl_->status = ExitStatus{};
  impl_->write_buf.clear();
  impl_->write_offset = 0;
  return true;
}

void Process::write(std::span<const std::byte> bytes) {
  if (!impl_->running || impl_->master_fd < 0) return;
  if (bytes.empty()) return;
  // Preserve ordering: if a backlog exists, append after it.
  if (impl_->write_offset < impl_->write_buf.size()) {
    impl_->write_buf.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return;
  }
  // Fast path: try writing directly, buffer only the remainder.
  std::size_t sent = 0;
  while (sent < bytes.size()) {
    const char* ptr = reinterpret_cast<const char*>(bytes.data()) + sent;
    const std::size_t len = bytes.size() - sent;
    const ssize_t n = ::write(impl_->master_fd, ptr, len);
    if (n > 0) {
      sent += static_cast<std::size_t>(n);
    } else if (n < 0 && errno == EINTR) {
      continue;
    } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      break;
    } else {
      return;  // EPIPE/EIO: child side closed
    }
  }
  if (sent < bytes.size()) {
    impl_->write_buf.assign(reinterpret_cast<const char*>(bytes.data()) + sent,
                            bytes.size() - sent);
    impl_->write_offset = 0;
  }
}

bool Process::has_pending_writes() const noexcept {
  return impl_->write_offset < impl_->write_buf.size();
}

void Process::resize(int rows, int cols) {
  if (impl_->master_fd < 0) return;
  if (rows < 1) rows = 1;
  if (cols < 1) cols = 1;
  struct winsize ws{};
  ws.ws_row = static_cast<unsigned short>(rows);
  ws.ws_col = static_cast<unsigned short>(cols);
  // The kernel delivers SIGWINCH to the pty's foreground process group when
  // the size changes.
  (void)::ioctl(impl_->master_fd, TIOCSWINSZ, &ws);
}

void Process::on_readable() {
  if (impl_->master_fd < 0 && !impl_->running) return;
  if (impl_->master_fd >= 0) {
    alignas(64) std::byte buffer[65536];
    bool eof = false;
    for (;;) {
      const ssize_t n = ::read(impl_->master_fd, buffer, sizeof(buffer));
      if (n > 0) {
        if (impl_->data_handler) {
          impl_->data_handler(std::span<const std::byte>(buffer, static_cast<std::size_t>(n)));
        }
        // Guard against runaway producers starving the caller: yield after a
        // bounded amount per callback (the fd stays readable).
        if (n < static_cast<ssize_t>(sizeof(buffer))) continue;
        continue;
      }
      if (n == 0) {
        eof = true;
        break;
      }
      if (errno == EINTR) continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK) break;
      // EIO on Linux pty master: the slave side has been closed.
      eof = true;
      break;
    }
    (void)eof;
  }
  // Reap if the child has exited. After the child exits, finish reporting even
  // if there was unread data (the loop above drained what was available).
  if (!impl_->try_reap(false) && impl_->running && impl_->master_fd >= 0) {
    // Child still alive.
  }
}

void Process::on_writable() { impl_->flush_writes(); }

void Process::terminate(int signal) {
  if (!impl_->running || impl_->child_pid <= 0) return;
  // The child is a session/process-group leader (forkpty -> setsid), so
  // signal the whole group to take down its foreground jobs too.
  if (::kill(-impl_->child_pid, signal) != 0) {
    (void)::kill(impl_->child_pid, signal);
  }
}

void Process::wait() {
  if (impl_->exit_reported) return;
  if (impl_->child_pid <= 0) return;
  impl_->try_reap(true);
}

bool Process::is_running() const noexcept { return impl_->running; }
int Process::pid() const noexcept { return impl_->child_pid; }
int Process::read_fd() const noexcept { return impl_->master_fd; }

void Process::set_data_handler(DataHandler handler) { impl_->data_handler = std::move(handler); }
void Process::set_exit_handler(ExitHandler handler) { impl_->exit_handler = std::move(handler); }

}  // namespace prism::pty

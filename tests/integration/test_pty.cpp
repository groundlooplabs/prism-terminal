// SPDX-License-Identifier: MIT
// Real-PTY integration tests (M1/T1.6): drives /bin/sh through prism::pty::Process.
#include <catch2/catch.hpp>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include <cerrno>
#include <poll.h>
#include <unistd.h>

#include "prism/pty/process.hpp"

using namespace prism::pty;
using Clock = std::chrono::steady_clock;

namespace {

struct Harness {
  Process proc;
  std::string out;
  bool exited = false;
  ExitStatus status;

  void configure() {
    proc.set_data_handler([this](std::span<const std::byte> bytes) {
      out.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    });
    proc.set_exit_handler([this](const ExitStatus& st) {
      exited = true;
      status = st;
    });
  }

  bool start(const Profile& profile, int rows = 24, int cols = 80) {
    configure();
    std::string err;
    const bool ok = proc.spawn(profile, rows, cols, &err);
    INFO("spawn error: " << err);
    return ok;
  }

  /// Pump the process until `pred()` is true or the timeout elapses.
  template <typename Pred>
  bool pump_until(Pred pred, int timeout_ms = 5000) {
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
    while (!pred()) {
      if (proc.has_pending_writes()) proc.on_writable();
      const int fd = proc.read_fd();
      if (fd < 0) {
        if (exited) break;
        // Exit handler not yet called but fd closed: should not happen; bail.
        break;
      }
      const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                            deadline - Clock::now())
                            .count();
      if (left <= 0) return false;
      pollfd pfd{};
      pfd.fd = fd;
      pfd.events = POLLIN;
      if (proc.has_pending_writes()) pfd.events |= POLLOUT;
      const int rc = ::poll(&pfd, 1, static_cast<int>(left));
      if (rc < 0) {
        if (errno == EINTR) continue;
        return false;
      }
      if (rc == 0) return false;
      if ((pfd.revents & POLLOUT) != 0) proc.on_writable();
      if ((pfd.revents & (POLLIN | POLLHUP | POLLERR)) != 0) proc.on_readable();
    }
    return pred();
  }
};

}  // namespace

TEST_CASE("pty: spawn /bin/sh -c, collect output and exit code", "[pty][integration]") {
  Harness h;
  Profile p;
  p.shell = "/bin/sh";
  p.args = {"-c", "printf 'hello from pty'; exit 3"};
  REQUIRE(h.start(p));
  REQUIRE(h.proc.is_running());
  REQUIRE(h.proc.pid() > 0);
  REQUIRE(h.proc.read_fd() >= 0);

  REQUIRE(h.pump_until([&] { return h.exited; }));
  REQUIRE(h.out == "hello from pty");
  REQUIRE(h.status.code == 3);
  REQUIRE(h.status.signal == 0);
  REQUIRE(h.status.exited());
  REQUIRE(!h.proc.is_running());
  REQUIRE(h.proc.pid() == -1);
  REQUIRE(h.proc.read_fd() == -1);
}

TEST_CASE("pty: environment, TERM, cwd are applied", "[pty][integration]") {
  Harness h;
  Profile p;
  p.shell = "/bin/sh";
  p.args = {"-c", R"(printf '%s|%s|%s' "$TERM" "$FOO" "$PWD")"};
  p.env = {{"FOO", "bar"}, {"TERM", "xterm-256color"}};
  p.cwd = "/tmp";
  REQUIRE(h.start(p));
  REQUIRE(h.pump_until([&] { return h.exited; }));
  REQUIRE(h.out == "xterm-256color|bar|/tmp");
  REQUIRE(h.status.code == 0);
}

TEST_CASE("pty: custom TERM and COLORTERM default", "[pty][integration]") {
  Harness h;
  Profile p;
  p.shell = "/bin/sh";
  p.term = "prism-test";
  p.args = {"-c", R"(printf '%s|%s' "$TERM" "${COLORTERM:-unset}")"};
  REQUIRE(h.start(p));
  REQUIRE(h.pump_until([&] { return h.exited; }));
  // COLORTERM comes from the parent environment if set, otherwise truecolor.
  const char* parent_colorterm = std::getenv("COLORTERM");
  const std::string expected_colorterm =
      (parent_colorterm != nullptr && parent_colorterm[0] != '\0') ? parent_colorterm
                                                                    : "truecolor";
  REQUIRE(h.out == "prism-test|" + expected_colorterm);
}

TEST_CASE("pty: interactive shell, stty size, resize SIGWINCH", "[pty][integration]") {
  Harness h;
  Profile p;
  p.shell = "/bin/sh";
  p.args = {"-i"};  // ensure an interactive shell even if argv0 heuristics vary
  REQUIRE(h.start(p, 24, 80));

  // Wait until `needle` has been printed and the shell is back at the prompt.
  // (Resizing while an interactive readline is mid-redraw makes bash restore
  // its cached window size, so synchronize on the prompt like a real user.)
  auto seen_then_prompt = [&](const std::string& needle) {
    const auto pos = h.out.find(needle);
    if (pos == std::string::npos) return false;
    return h.out.find("PRISM> ", pos + needle.size()) != std::string::npos;
  };

  h.proc.write("PS1='PRISM> '\n");
  REQUIRE(h.pump_until([&] { return h.out.find("PRISM> ") != std::string::npos; }));

  h.proc.write("printf 'RE''ADY\\n'\n");
  REQUIRE(h.pump_until([&] { return seen_then_prompt("READY"); }));

  h.proc.write("stty size; echo SIZ''E1\n");
  REQUIRE(h.pump_until([&] { return seen_then_prompt("SIZE1"); }));
  REQUIRE(h.out.find("24 80") != std::string::npos);

  h.proc.resize(30, 100);
  h.proc.write("stty size; echo SIZ''E2\n");
  REQUIRE(h.pump_until([&] { return seen_then_prompt("SIZE2"); }));
  REQUIRE(h.out.find("30 100") != std::string::npos);

  h.proc.write("exit 7\n");
  REQUIRE(h.pump_until([&] { return h.exited; }));
  REQUIRE(h.status.code == 7);
}

TEST_CASE("pty: large non-blocking write is buffered and flushed", "[pty][integration]") {
  Harness h;
  Profile p;
  p.shell = "/bin/sh";
  p.args = {"-c", "stty raw -echo; printf 'GO'; head -c 131072 | wc -c"};
  REQUIRE(h.start(p));
  // Wait until the child has switched the pty to raw mode before sending data.
  REQUIRE(h.pump_until([&] { return h.out.find("GO") != std::string::npos; }));

  const std::string payload(131072, 'a');
  h.proc.write(payload);
  REQUIRE(h.pump_until([&] { return h.exited; }, 10000));
  REQUIRE(h.out.find("131072") != std::string::npos);
  REQUIRE(h.status.code == 0);
}

TEST_CASE("pty: terminate sends signal to the child group", "[pty][integration]") {
  Harness h;
  Profile p;
  p.shell = "/bin/sh";
  p.args = {"-c", "sleep 30"};
  REQUIRE(h.start(p));
  REQUIRE(h.proc.is_running());
  h.proc.terminate(SIGTERM);
  REQUIRE(h.pump_until([&] { return h.exited; }, 5000));
  REQUIRE(!h.proc.is_running());
  REQUIRE(h.status.signal == SIGTERM);
}

TEST_CASE("pty: destructor reaps a still-running child", "[pty][integration]") {
  int child_pid = 0;
  {
    Harness h;
    Profile p;
    p.shell = "/bin/sh";
    p.args = {"-c", "sleep 30"};
    REQUIRE(h.start(p));
    child_pid = h.proc.pid();
    REQUIRE(child_pid > 0);
  }
  // Destructor sent SIGHUP and waited: the pid must be gone (no zombie).
  REQUIRE(::kill(child_pid, 0) != 0);
  REQUIRE(errno == ESRCH);
}

TEST_CASE("pty: default shell detection and exec failure reporting", "[pty]") {
  const std::string shell = default_shell();
  REQUIRE(!shell.empty());
  REQUIRE(shell[0] == '/');
  REQUIRE(::access(shell.c_str(), X_OK) == 0);

  Harness h;
  Profile p;
  p.shell = "/nonexistent/prism-shell";
  REQUIRE(h.start(p));
  REQUIRE(h.pump_until([&] { return h.exited; }));
  REQUIRE(h.status.code == 127);
  REQUIRE(!h.proc.is_running());
}

TEST_CASE("pty: double spawn is rejected", "[pty]") {
  Harness h;
  Profile p;
  p.shell = "/bin/sh";
  p.args = {"-c", "sleep 5"};
  REQUIRE(h.start(p));
  std::string err;
  REQUIRE(!h.proc.spawn(p, 24, 80, &err));
  REQUIRE(err.find("already") != std::string::npos);
  h.proc.terminate(SIGKILL);
  REQUIRE(h.pump_until([&] { return h.exited; }));
}

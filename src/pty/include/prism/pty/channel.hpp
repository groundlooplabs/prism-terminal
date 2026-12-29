// SPDX-License-Identifier: MIT
// Prism pty — the byte stream a session talks to: a child process on a
// pseudo-terminal (Process) or a serial line (SerialPort). Qt-free.
#pragma once

#include <cstddef>
#include <functional>
#include <span>
#include <string_view>

namespace prism::pty {

/// Result of process termination (a lost serial line reports code -1).
struct ExitStatus {
  int code = -1;   ///< Exit code when exited normally.
  int signal = 0;  ///< Terminating signal, or 0.
  bool exited() const noexcept { return code >= 0; }
};

class Channel {
 public:
  using DataHandler = std::function<void(std::span<const std::byte>)>;
  using ExitHandler = std::function<void(const ExitStatus&)>;

  virtual ~Channel() = default;

  /// Queue bytes for the other end. Non-blocking.
  virtual void write(std::span<const std::byte> bytes) = 0;
  void write(std::string_view bytes) {
    write(
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()));
  }
  virtual bool has_pending_writes() const noexcept = 0;
  virtual void resize(int rows, int cols) = 0;
  virtual void on_readable() = 0;
  virtual void on_writable() = 0;
  virtual void terminate(int signal) = 0;
  /// Descriptor to watch for readiness; -1 when closed.
  virtual int read_fd() const noexcept = 0;
  virtual void set_data_handler(DataHandler handler) = 0;
  virtual void set_exit_handler(ExitHandler handler) = 0;
};

}  // namespace prism::pty

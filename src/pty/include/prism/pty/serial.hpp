// SPDX-License-Identifier: MIT
// Prism pty — serial line (termios) and serial port discovery. Qt-free.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "prism/pty/channel.hpp"

namespace prism::pty {

struct SerialConfig {
  enum class Parity { None, Even, Odd };
  enum class Flow { None, Hardware, Software };
  /// What the Enter key sends.
  enum class Enter { Cr, Lf, CrLf };

  std::string device;
  int baud = 115200;
  int data_bits = 8;
  Parity parity = Parity::None;
  int stop_bits = 1;
  Flow flow = Flow::None;
  Enter enter = Enter::Cr;
  bool backspace_sends_ctrl_h = false;  ///< Default is DEL.
  bool local_echo = false;
  bool implicit_cr = false;  ///< Treat a received LF as CR LF.
  bool auto_reconnect = true;

  /// Short line settings, e.g. "115200 8N1".
  std::string line_summary() const;
};

/// An open serial port. Holds an exclusive lock while open.
class SerialPort final : public Channel {
 public:
  SerialPort();
  ~SerialPort() override;
  SerialPort(const SerialPort&) = delete;
  SerialPort& operator=(const SerialPort&) = delete;

  /// Open and configure `config.device`, closing any previous port. Returns
  /// false and sets *error (suitable for showing to the user) on failure. The
  /// config is remembered either way, so it can be retried.
  bool open(const SerialConfig& config, std::string* error = nullptr);
  void close();
  bool is_open() const noexcept;
  const SerialConfig& config() const noexcept;
  /// Why the exit handler last fired.
  const std::string& last_error() const noexcept;
  /// Hold the line in the break condition for about a quarter second.
  void send_break();

  /// Writes apply the Enter and Backspace settings to CR and DEL.
  void write(std::span<const std::byte> bytes) override;
  using Channel::write;
  bool has_pending_writes() const noexcept override;
  void resize(int, int) override {}  // a serial line has no window size
  void on_readable() override;
  void on_writable() override;
  void terminate(int) override { close(); }
  int read_fd() const noexcept override;
  void set_data_handler(DataHandler handler) override;
  void set_exit_handler(ExitHandler handler) override;

 private:
  void fail(const std::string& reason);
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

struct SerialPortInfo {
  std::string device;       ///< e.g. "/dev/ttyUSB0"
  std::string description;  ///< USB manufacturer/product when known.
};

/// Serial ports backed by real hardware, sorted by name (USB adapters first).
/// The roots are overridable for tests.
std::vector<SerialPortInfo> list_serial_ports(const std::string& sys_root = "/sys",
                                              const std::string& dev_root = "/dev");

}  // namespace prism::pty

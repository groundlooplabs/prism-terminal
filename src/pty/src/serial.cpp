// SPDX-License-Identifier: MIT
#include "prism/pty/serial.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>

#include <fcntl.h>
#include <grp.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

#include "serial_baud.hpp"

namespace prism::pty {

namespace {

// A device that stops draining must not grow the backlog without bound.
constexpr std::size_t kMaxPendingBytes = 4 * 1024 * 1024;

std::string open_error(const std::string& device, int error) {
  if (error == ENOENT) return device + " does not exist";
  if (error == EBUSY || error == EWOULDBLOCK) return device + " is in use by another program";
  if (error == EACCES || error == EPERM) {
    std::string out = "Permission denied for " + device;
    struct stat st{};
    if (::stat(device.c_str(), &st) == 0) {
      if (const struct group* g = ::getgrgid(st.st_gid); g != nullptr) {
        const std::string name = g->gr_name;
        out += ". Run: sudo usermod -aG " + name + " $USER, then log in again";
      }
    }
    return out;
  }
  return device + ": " + std::strerror(error);
}

bool configure(int fd, const SerialConfig& c) {
  struct termios tio{};
  if (::tcgetattr(fd, &tio) != 0) return false;
  ::cfmakeraw(&tio);
  tio.c_cflag &= ~static_cast<tcflag_t>(CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS);
  tio.c_iflag &= ~static_cast<tcflag_t>(IXON | IXOFF | IXANY | INPCK);
  tio.c_cflag |= CLOCAL | CREAD;
  switch (c.data_bits) {
    case 5: tio.c_cflag |= CS5; break;
    case 6: tio.c_cflag |= CS6; break;
    case 7: tio.c_cflag |= CS7; break;
    default: tio.c_cflag |= CS8; break;
  }
  if (c.parity != SerialConfig::Parity::None) tio.c_cflag |= PARENB;
  if (c.parity == SerialConfig::Parity::Odd) tio.c_cflag |= PARODD;
  if (c.stop_bits == 2) tio.c_cflag |= CSTOPB;
  if (c.flow == SerialConfig::Flow::Hardware) tio.c_cflag |= CRTSCTS;
  if (c.flow == SerialConfig::Flow::Software) tio.c_iflag |= IXON | IXOFF;
  // With O_NONBLOCK, VMIN=1 makes "no data" EAGAIN and leaves 0 for hangup.
  tio.c_cc[VMIN] = 1;
  tio.c_cc[VTIME] = 0;
  return ::tcsetattr(fd, TCSANOW, &tio) == 0 && detail::set_baud_rate(fd, c.baud);
}

std::string read_line(const std::filesystem::path& path) {
  std::ifstream in(path);
  std::string line;
  std::getline(in, line);
  while (!line.empty() && (line.back() == ' ' || line.back() == '\r')) line.pop_back();
  return line;
}

/// The USB strings live a few levels above the tty's interface directory.
std::string usb_description(std::filesystem::path dir) {
  std::error_code ec;
  dir = std::filesystem::canonical(dir, ec);
  if (ec) return {};
  for (int i = 0; i < 4 && dir.has_relative_path(); ++i, dir = dir.parent_path()) {
    const std::string product = read_line(dir / "product");
    if (product.empty()) continue;
    const std::string maker = read_line(dir / "manufacturer");
    return maker.empty() ? product : maker + " " + product;
  }
  return {};
}

}  // namespace

std::string SerialConfig::line_summary() const {
  const char p = parity == Parity::Even ? 'E' : (parity == Parity::Odd ? 'O' : 'N');
  return std::to_string(baud) + " " + std::to_string(data_bits) + p + std::to_string(stop_bits);
}

struct SerialPort::Impl {
  int fd = -1;
  SerialConfig config;
  std::string error;
  std::string pending;
  DataHandler data_handler;
  ExitHandler exit_handler;
};

SerialPort::SerialPort() : impl_(std::make_unique<Impl>()) {}
SerialPort::~SerialPort() { close(); }

bool SerialPort::open(const SerialConfig& config, std::string* error) {
  const SerialConfig next = config;  // `config` may alias impl_->config
  close();
  impl_->config = next;
  auto report = [&](const std::string& message) {
    impl_->error = message;
    if (error != nullptr) *error = message;
    return false;
  };
  if (next.device.empty()) return report("No serial device given");
  if (next.baud <= 0) return report("Baud rate must be a positive number");
  const int fd = ::open(next.device.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) return report(open_error(next.device, errno));
  if (::isatty(fd) == 0) {
    ::close(fd);
    return report(next.device + " is not a serial device");
  }
  if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
    ::close(fd);
    return report(open_error(next.device, EBUSY));
  }
  if (!configure(fd, next)) {
    ::close(fd);
    return report("Cannot configure " + next.device + " for " + next.line_summary());
  }
  (void)::ioctl(fd, TIOCEXCL);
  impl_->fd = fd;
  impl_->error.clear();
  return true;
}

void SerialPort::close() {
  if (impl_->fd < 0) return;
  // Drop unsent output first: close() would otherwise wait for a stalled line.
  (void)::tcflush(impl_->fd, TCOFLUSH);
  (void)::ioctl(impl_->fd, TIOCNXCL);
  ::close(impl_->fd);
  impl_->fd = -1;
  impl_->pending.clear();
}

bool SerialPort::is_open() const noexcept { return impl_->fd >= 0; }
const SerialConfig& SerialPort::config() const noexcept { return impl_->config; }
const std::string& SerialPort::last_error() const noexcept { return impl_->error; }
int SerialPort::read_fd() const noexcept { return impl_->fd; }
bool SerialPort::has_pending_writes() const noexcept { return !impl_->pending.empty(); }
void SerialPort::set_data_handler(DataHandler handler) { impl_->data_handler = std::move(handler); }
void SerialPort::set_exit_handler(ExitHandler handler) { impl_->exit_handler = std::move(handler); }

void SerialPort::send_break() {
  if (impl_->fd >= 0) (void)::tcsendbreak(impl_->fd, 0);
}

void SerialPort::fail(const std::string& reason) {
  if (impl_->fd < 0) return;
  close();
  impl_->error = reason;
  if (impl_->exit_handler) impl_->exit_handler(ExitStatus{});
}

void SerialPort::write(std::span<const std::byte> bytes) {
  if (impl_->fd < 0 || impl_->pending.size() > kMaxPendingBytes) return;
  for (const std::byte b : bytes) {
    const char c = static_cast<char>(b);
    if (c == '\r' && impl_->config.enter == SerialConfig::Enter::Lf) {
      impl_->pending += '\n';
    } else if (c == '\r' && impl_->config.enter == SerialConfig::Enter::CrLf) {
      impl_->pending += "\r\n";
    } else if (c == '\x7f' && impl_->config.backspace_sends_ctrl_h) {
      impl_->pending += '\b';
    } else {
      impl_->pending += c;
    }
  }
  on_writable();
}

void SerialPort::on_writable() {
  while (impl_->fd >= 0 && !impl_->pending.empty()) {
    const ssize_t n = ::write(impl_->fd, impl_->pending.data(), impl_->pending.size());
    if (n > 0) {
      impl_->pending.erase(0, static_cast<std::size_t>(n));
    } else if (n < 0 && errno == EINTR) {
      continue;
    } else if (n == 0 || errno == EAGAIN || errno == EWOULDBLOCK) {
      break;
    } else {
      fail(std::strerror(errno));
    }
  }
}

void SerialPort::on_readable() {
  std::byte buffer[4096];
  std::string expanded;
  // Bounded: a device that never pauses must not starve the event loop.
  for (int round = 0; round < 16 && impl_->fd >= 0; ++round) {
    const ssize_t n = ::read(impl_->fd, buffer, sizeof(buffer));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
    if (n <= 0) {
      fail("device disconnected");
      return;
    }
    if (!impl_->data_handler) continue;
    std::span<const std::byte> data(buffer, static_cast<std::size_t>(n));
    if (impl_->config.implicit_cr) {
      expanded.clear();
      for (const std::byte b : data) {
        if (b == std::byte{'\n'}) expanded += '\r';
        expanded += static_cast<char>(b);
      }
      data = std::as_bytes(std::span(expanded));
    }
    impl_->data_handler(data);
  }
}

std::vector<SerialPortInfo> list_serial_ports(const std::string& sys_root,
                                              const std::string& dev_root) {
  namespace fs = std::filesystem;
  std::vector<SerialPortInfo> out;
  std::error_code ec;
  for (fs::directory_iterator it(fs::path(sys_root) / "class" / "tty", ec), end; !ec && it != end;
       it.increment(ec)) {
    const std::string name = it->path().filename().string();
    const fs::path device = it->path() / "device";
    std::error_code probe;
    // Virtual consoles and ptys have no backing device.
    if (!fs::exists(device, probe) && name.rfind("rfcomm", 0) != 0) continue;
    // The 8250 driver registers empty ttyS slots; type 0 means no UART there.
    if (name.rfind("ttyS", 0) == 0 && read_line(it->path() / "type") == "0") continue;
    out.push_back({dev_root + "/" + name, usb_description(device)});
  }
  auto rank = [](const SerialPortInfo& p) {
    return p.device.find("ttyS") != std::string::npos ? 1 : 0;
  };
  std::sort(out.begin(), out.end(), [&](const SerialPortInfo& a, const SerialPortInfo& b) {
    if (rank(a) != rank(b)) return rank(a) < rank(b);
    if (a.device.size() != b.device.size()) return a.device.size() < b.device.size();
    return a.device < b.device;
  });
  return out;
}

}  // namespace prism::pty

// SPDX-License-Identifier: MIT
// Serial port and serial session tests. The slave side of a pseudo-terminal
// stands in for the serial device; the test plays the device on the master.
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QThread>

#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>

#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <unistd.h>

#include "prism/pty/serial.hpp"
#include "prism/session/workspace.hpp"

using prism::pty::SerialConfig;
using prism::pty::SerialPort;
using namespace prism::session;

namespace {

struct FakeDevice {
  int master = -1;
  std::string path;

  FakeDevice() {
    int slave = -1;
    char name[256];
    REQUIRE(::openpty(&master, &slave, name, nullptr, nullptr) == 0);
    path = name;
    ::close(slave);
  }
  ~FakeDevice() { unplug(); }
  void unplug() {
    if (master >= 0) ::close(master);
    master = -1;
  }
  void send(const std::string& text) const {
    REQUIRE(::write(master, text.data(), text.size()) == static_cast<ssize_t>(text.size()));
  }
  std::string receive(std::size_t at_least) const {
    std::string out;
    while (out.size() < at_least) {
      pollfd p{master, POLLIN, 0};
      if (::poll(&p, 1, 2000) <= 0) break;
      char buf[256];
      const ssize_t n = ::read(master, buf, sizeof(buf));
      if (n <= 0) break;
      out.append(buf, static_cast<std::size_t>(n));
    }
    return out;
  }
  SerialConfig config() const {
    SerialConfig c;
    c.device = path;
    return c;
  }
};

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

std::string screen(const Session* s) {
  std::string out;
  if (s == nullptr || !s->snapshot()) return out;
  for (const auto& row : s->snapshot()->view) {
    std::string line;
    for (const auto& cell : row.cells) {
      if (!cell.is_continuation() && cell.codepoint != 0) {
        prism::vtcore::append_utf8(line, cell.codepoint);
      }
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    out += line;
    out += '\n';
  }
  return out;
}

}  // namespace

TEST_CASE("SerialPort: translates Enter, Backspace and received line feeds", "[serial]") {
  FakeDevice device;
  SerialConfig config = device.config();
  config.baud = 74880;  // not a POSIX B* constant
  config.enter = SerialConfig::Enter::CrLf;
  config.backspace_sends_ctrl_h = true;
  config.implicit_cr = true;

  SerialPort port;
  std::string error;
  REQUIRE(port.open(config, &error));
  port.write(std::string_view("ab\x7f\r"));
  REQUIRE(device.receive(5) == "ab\b\r\n");

  std::string got;
  port.set_data_handler([&](std::span<const std::byte> bytes) {
    got.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  });
  device.send("x\ny");
  pollfd p{port.read_fd(), POLLIN, 0};
  REQUIRE(::poll(&p, 1, 2000) == 1);
  port.on_readable();
  REQUIRE(got == "x\r\ny");

  // The port is exclusive while open.
  SerialPort second;
  REQUIRE_FALSE(second.open(config, &error));
  REQUIRE(error.find("in use") != std::string::npos);
}

TEST_CASE("SerialPort: open failures are explained", "[serial]") {
  SerialPort port;
  std::string error;
  SerialConfig config;
  REQUIRE_FALSE(port.open(config, &error));
  config.device = "/nonexistent/ttyUSB9";
  REQUIRE_FALSE(port.open(config, &error));
  REQUIRE(error.find("does not exist") != std::string::npos);
  config.device = "/dev/null";
  REQUIRE_FALSE(port.open(config, &error));
  REQUIRE(error.find("not a serial device") != std::string::npos);
}

TEST_CASE("list_serial_ports: real hardware only, USB adapters first", "[serial]") {
  namespace fs = std::filesystem;
  QTemporaryDir dir;
  const fs::path sys = dir.path().toStdString();
  const fs::path tty = sys / "class" / "tty";
  const fs::path usb = sys / "usb1";
  fs::create_directories(usb / "iface");
  std::ofstream(usb / "product") << "UART Bridge\n";
  std::ofstream(usb / "manufacturer") << "Acme\n";
  for (const char* name : {"tty0", "ttyS0", "ttyS1", "ttyUSB0"}) fs::create_directories(tty / name);
  fs::create_directories(tty / "ttyS0" / "device");
  fs::create_directories(tty / "ttyS1" / "device");
  std::ofstream(tty / "ttyS0" / "type") << "0\n";  // empty 8250 slot
  std::ofstream(tty / "ttyS1" / "type") << "4\n";
  fs::create_directory_symlink(usb / "iface", tty / "ttyUSB0" / "device");

  const auto ports = prism::pty::list_serial_ports(sys.string(), "/dev");
  REQUIRE(ports.size() == 2);
  REQUIRE(ports[0].device == "/dev/ttyUSB0");
  REQUIRE(ports[0].description == "Acme UART Bridge");
  REQUIRE(ports[1].device == "/dev/ttyS1");
}

TEST_CASE("Serial session: traffic, local echo, disconnect and reconnect", "[serial]") {
  FakeDevice device;
  SerialConfig config = device.config();
  config.local_echo = true;
  config.auto_reconnect = false;
  auto port = std::make_shared<SerialPort>();
  REQUIRE(port->open(config, nullptr));

  Workspace workspace;
  workspace.newSerialTab(port);
  Session* s = workspace.activeSession();
  REQUIRE(s != nullptr);
  REQUIRE(s->isSerial());
  REQUIRE(s->serialSummary().contains("115200 8N1"));

  device.send("boot ok\r\n");
  REQUIRE(wait_until([&] { return screen(s).find("boot ok") != std::string::npos; }));
  s->write("help\r");
  REQUIRE(device.receive(5) == "help\r");
  REQUIRE(wait_until([&] { return screen(s).find("help") != std::string::npos; }));

  s->toggleConnection();
  REQUIRE(wait_until([&] { return !s->isRunning(); }));
  REQUIRE_FALSE(s->isWaiting());
  s->toggleConnection();
  REQUIRE(wait_until([&] { return s->isRunning(); }));
  device.send("again\r\n");
  REQUIRE(wait_until([&] { return screen(s).find("again") != std::string::npos; }));

  // Unplugging keeps the scrollback and says why.
  device.unplug();
  REQUIRE(wait_until([&] { return !s->isRunning(); }));
  REQUIRE(wait_until([&] { return screen(s).find("device disconnected") != std::string::npos; }));
  REQUIRE(screen(s).find("boot ok") != std::string::npos);
}

TEST_CASE("Serial session: a lost line is retried until it returns", "[serial]") {
  // The device path is a symlink so it can disappear and come back.
  QTemporaryDir dir;
  const std::string link = dir.filePath("ttyUSB0").toStdString();
  auto first = std::make_unique<FakeDevice>();
  std::filesystem::create_symlink(first->path, link);
  SerialConfig config;
  config.device = link;
  auto port = std::make_shared<SerialPort>();
  REQUIRE(port->open(config, nullptr));

  Workspace workspace;
  workspace.newSerialTab(port);
  Session* s = workspace.activeSession();
  std::filesystem::remove(link);
  first->unplug();
  REQUIRE(wait_until([&] { return s->isWaiting(); }));

  FakeDevice second;
  std::filesystem::create_symlink(second.path, link);
  REQUIRE(wait_until([&] { return s->isRunning() && !s->isWaiting(); }));
  second.send("back\r\n");
  REQUIRE(wait_until([&] { return screen(s).find("back") != std::string::npos; }));
}

TEST_CASE("Workspace: serial panes are not saved", "[serial]") {
  FakeDevice device;
  auto port = std::make_shared<SerialPort>();
  REQUIRE(port->open(device.config(), nullptr));

  Workspace workspace;
  workspace.setDefaultProfile({"/bin/sh", {"-c", "read x"}, {}, {}, false, "xterm-256color"});
  workspace.newSerialTab(port);  // tab 0: serial only
  workspace.newTab();            // tab 1: shell
  workspace.newSerialTab(std::make_shared<SerialPort>());
  workspace.closeTab(2);
  workspace.setActiveTab(1);

  QJsonObject state = workspace.saveState();
  REQUIRE(state["tabs"].toArray().size() == 1);
  REQUIRE(state["activeTab"].toInt() == 0);

  // A serial pane split with a shell keeps only the shell.
  workspace.setActiveTab(0);
  REQUIRE(workspace.splitFocused(true) != 0);
  state = workspace.saveState();
  REQUIRE(state["tabs"].toArray().size() == 2);
  Workspace restored;
  restored.setDefaultProfile(workspace.defaultProfile());
  REQUIRE(restored.restoreState(state));
  REQUIRE(restored.panesModel()->rowCount() == 1);
}

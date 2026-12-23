// SPDX-License-Identifier: MIT
// CLI parser and single-instance IPC tests (T7.2).
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QThread>

#include <functional>
#include <vector>

#include "prism/app/cli.hpp"
#include "prism/app/ipc.hpp"

using namespace prism::app;

namespace {

struct EnvGuard {
  QByteArray name;
  QByteArray old;
  EnvGuard(const char* n, const QByteArray& value) : name(n), old(qgetenv(n)) {
    if (value.isNull()) qunsetenv(n);
    else qputenv(n, value);
  }
  ~EnvGuard() {
    if (old.isEmpty()) qunsetenv(name.constData());
    else qputenv(name.constData(), old);
  }
};

bool wait_until(const std::function<bool()>& pred, int timeout_ms = 2000) {
  QElapsedTimer timer;
  timer.start();
  while (!pred()) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    if (timer.elapsed() > timeout_ms) return false;
    QThread::msleep(2);
  }
  QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
  return true;
}

CliOptions parse(std::vector<std::string> args) {
  std::vector<char*> argv;
  argv.reserve(args.size() + 1);
  std::string prog = "prism";
  argv.push_back(prog.data());
  for (auto& a : args) argv.push_back(a.data());
  return parse_cli(static_cast<int>(argv.size()), argv.data());
}

}  // namespace

TEST_CASE("CLI: help, version and option parsing", "[cli]") {
  REQUIRE(prism_version() == "0.8.0");
  const QString help = cli_help_text();
  REQUIRE(help.contains("--profile <name>"));
  REQUIRE(help.contains("-e, --command"));
  REQUIRE(help.contains("prism -e <command>"));
  REQUIRE(help.contains("--working-directory <dir>"));
  REQUIRE(help.contains("--config <path>"));
  REQUIRE(help.contains("--omarchy"));
  REQUIRE(help.contains("--no-omarchy"));
  REQUIRE(help.contains("--log-level"));
  REQUIRE(help.contains("prism msg <command>"));
  REQUIRE(help.contains("new-tab"));
  REQUIRE(help.contains("doctor"));

  {
    const auto c = parse({"--help"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.help);
  }
  {
    const auto c = parse({"-h"});
    REQUIRE(c.help);
  }
  {
    const auto c = parse({"--version"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.version);
  }
  {
    const auto c = parse({"-V"});
    REQUIRE(c.version);
  }
  {
    const auto c = parse({"--profile", "work", "--working-directory", "/tmp", "--config",
                          "/tmp/p.toml", "--omarchy", "--log-level", "debug"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.has_profile);
    REQUIRE(c.profile == "work");
    REQUIRE(c.has_working_directory);
    REQUIRE(c.working_directory == "/tmp");
    REQUIRE(c.config_path == "/tmp/p.toml");
    REQUIRE(c.omarchy == 1);
    REQUIRE(c.log_level == "debug");
  }
  {
    const auto c = parse({"--profile=dev", "--working-directory=/var/tmp", "--config=/x/y.toml",
                          "--no-omarchy", "--log-level=warning"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.profile == "dev");
    REQUIRE(c.working_directory == "/var/tmp");
    REQUIRE(c.config_path == "/x/y.toml");
    REQUIRE(c.omarchy == 0);
    REQUIRE(c.log_level == "warning");
  }
  {
    const auto c = parse({"msg", "new-tab"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.msg);
    REQUIRE(c.message_command == "new-tab");
  }
  {
    const auto c = parse({"msg", "command", "pane.splitRight"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.message_command == "command pane.splitRight");
  }
  {
    const auto c = parse({"msg", "--help"});
    REQUIRE(c.help);
  }
  {
    const auto c = parse({"doctor"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.doctor);
  }
  {
    // `-e` consumes the rest of argv verbatim, including command flags.
    const auto c = parse({"-e", "btop"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.has_command);
    REQUIRE(c.command == QStringList{"btop"});
  }
  {
    const auto c = parse({"-e", "btop", "--theme", "x", "-d", "5"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.command == QStringList{"btop", "--theme", "x", "-d", "5"});
  }
  {
    const auto c = parse({"--command", "htop", "-d", "5"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.command == QStringList{"htop", "-d", "5"});
  }
  {
    const auto c = parse({"--command=ls", "-l", "/tmp"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.command == QStringList{"ls", "-l", "/tmp"});
  }
  {
    // Options before -e (e.g. xdg-terminal-exec's --working-directory) apply.
    const auto c = parse({"--working-directory=/tmp", "-e", "btop"});
    REQUIRE(c.error.isEmpty());
    REQUIRE(c.has_working_directory);
    REQUIRE(c.working_directory == "/tmp");
    REQUIRE(c.command == QStringList{"btop"});
  }
  REQUIRE(parse({"-e"}).error.contains("-e requires a command"));
  REQUIRE(parse({"--command="}).error.contains("non-empty"));
  REQUIRE(parse({"doctor", "-e", "btop"}).error.contains("unexpected argument"));
  REQUIRE(parse({"doctor", "extra"}).error.contains("unexpected argument"));
  // Errors.
  REQUIRE(parse({"--bogus"}).error.contains("unknown option"));
  REQUIRE(parse({"--profile"}).error.contains("requires a value"));
  REQUIRE(parse({"--working-directory"}).error.contains("requires a value"));
  REQUIRE(parse({"--profile="}).error.contains("non-empty"));
  REQUIRE(parse({"--omarchy", "--no-omarchy"}).error.contains("mutually exclusive"));
  REQUIRE(parse({"--log-level", "verbose"}).error.contains("invalid --log-level"));
  REQUIRE(parse({"msg"}).error.contains("msg requires a command"));
  REQUIRE(parse({"unexpected"}).error.contains("unexpected argument"));
  REQUIRE(parse({"--", "extra"}).error.contains("unexpected argument"));
}

TEST_CASE("IPC: socket naming, server listen and client send", "[ipc]") {
  QTemporaryDir tmp;
  REQUIRE(tmp.isValid());
  EnvGuard runtime("XDG_RUNTIME_DIR", tmp.path().toUtf8());
  EnvGuard wayland("WAYLAND_DISPLAY", "wayland-1");
  EnvGuard display("DISPLAY", QByteArray());
  EnvGuard override_sock("PRISM_IPC_SOCKET", QByteArray());

  const QString name = default_ipc_socket_name();
  REQUIRE(name == tmp.path() + "/prism/ipc-wayland-1");
  {
    EnvGuard sock("PRISM_IPC_SOCKET", (tmp.path() + "/custom.sock").toUtf8());
    REQUIRE(default_ipc_socket_name() == tmp.path() + "/custom.sock");
  }

  // Default-derived path works for server and client.
  QString errors;
  IpcServer server;
  REQUIRE(server.listen(QString(), &errors));
  REQUIRE(server.isListening());
  REQUIRE(server.socketName() == name);
  REQUIRE(QFileInfo::exists(name));

  QStringList received;
  QObject::connect(&server, &IpcServer::messageReceived,
                   [&](const QString& command) { received << command; });

  QString err;
  REQUIRE(sendIpcMessage("new-tab", &err));
  REQUIRE(err.isEmpty());
  REQUIRE(wait_until([&] { return received.size() == 1; }));
  REQUIRE(received[0] == "new-tab");

  REQUIRE(sendIpcMessage("pane.splitRight", &err));
  REQUIRE(wait_until([&] { return received.size() == 2; }));
  REQUIRE(received[1] == "pane.splitRight");

  // Invalid/empty commands are ignored by the server.
  {
    QLocalSocket socket;
    socket.connectToServer(server.socketName());
    REQUIRE(wait_until([&] { return socket.state() == QLocalSocket::ConnectedState; }));
    socket.write("\n");
    socket.flush();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
    REQUIRE(received.size() == 2);
    socket.disconnectFromServer();
  }

  server.close();
  REQUIRE_FALSE(server.isListening());
  REQUIRE_FALSE(QFileInfo::exists(name));
  REQUIRE_FALSE(sendIpcMessage("show", &err, 150));
  REQUIRE_FALSE(err.isEmpty());

  // Explicit socket path + stale socket cleanup on listen.
  const QString explicit_path = tmp.path() + "/explicit/sock";
  QDir().mkpath(tmp.path() + "/explicit");
  {
    QFile stale(explicit_path);
    REQUIRE(stale.open(QIODevice::WriteOnly));
    stale.write("stale");
  }
  IpcServer server2;
  REQUIRE(server2.listen(explicit_path, &errors));
  REQUIRE(server2.socketName() == explicit_path);
  REQUIRE(server2.isListening());

  // Bad socket path fails cleanly.
  IpcServer server3;
  QString bad_err;
  REQUIRE_FALSE(server3.listen("/proc/no-such-dir/sock", &bad_err));
  REQUIRE_FALSE(bad_err.isEmpty());
}

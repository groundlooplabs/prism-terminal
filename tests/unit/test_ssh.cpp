// SPDX-License-Identifier: MIT
// SSH connection tests: validation, argv, storage, ssh config parsing and
// sessions. A fake `ssh` script stands in for the client; nothing connects.
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QThread>

#include <functional>

#include <fcntl.h>
#include <unistd.h>

#include "prism/session/ssh.hpp"
#include "prism/session/workspace.hpp"

using namespace prism::session;

namespace {

SshProfile profile(const QString& host) {
  SshProfile p;
  p.name = p.host = host;
  return p;
}

void write_file(const QString& path, const QByteArray& data) {
  QFile f(path);
  REQUIRE(f.open(QIODevice::WriteOnly));
  REQUIRE(f.write(data) == data.size());
}

bool wait_until(const std::function<bool()>& done) {
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < 5000) {
    if (done()) return true;
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(2);
  }
  return done();
}

QString screen_text(const Session& s) {
  const auto snap = s.snapshot();
  if (!snap) return {};
  QString out;
  for (const auto& row : snap->view) {
    for (const auto& cell : row.cells) {
      if (cell.codepoint != 0) out += QChar::fromUcs4(cell.codepoint);
    }
    out += u'\n';
  }
  return out;
}

}  // namespace

TEST_CASE("Ssh: values that could inject options or shell text are rejected", "[ssh]") {
  for (const char* host : {"example.com", "my-alias", "10.0.0.1", "::1", "fe80::1%eth0", "a_b"}) {
    INFO(host);
    CHECK(ssh_validate(profile(host)).isEmpty());
  }
  for (const char* host : {"", "-oProxyCommand=id", "a b", "a;id", "a`id`", "$(id)", "a|b", "a\nb",
                           "user@host", "host:22", "ssh://host", "a%h", "'a'", "a\\b"}) {
    INFO(host);
    CHECK_FALSE(ssh_validate(profile(host)).isEmpty());
  }
  auto check_bad = [](auto&& edit) {
    SshProfile p = profile("example.com");
    edit(p);
    const QString error = ssh_validate(p);
    CHECK_FALSE(error.isEmpty());
    CHECK_FALSE(error.contains("hunter2"));  // never echo a mistyped secret
  };
  check_bad([](SshProfile& p) { p.user = "-lroot"; });
  check_bad([](SshProfile& p) { p.user = "me:hunter2"; });
  check_bad([](SshProfile& p) { p.user = "me;hunter2"; });
  check_bad([](SshProfile& p) { p.port = 70000; });
  check_bad([](SshProfile& p) { p.port = -1; });
  check_bad([](SshProfile& p) { p.identity = "relative/key"; });
  check_bad([](SshProfile& p) { p.identity = "~/${HOME}/key"; });
  check_bad([](SshProfile& p) { p.identity = "/keys/%h"; });
  check_bad([](SshProfile& p) {
    p.identity =
        "-----BEGIN OPENSSH "
        "PRIVATE KEY----- hunter2";
  });
  check_bad([](SshProfile& p) { p.jump = "me:hunter2@bastion"; });
  check_bad([](SshProfile& p) { p.jump = "-oProxyCommand=id"; });
  check_bad([](SshProfile& p) { p.jump = "a,,b"; });
  check_bad([](SshProfile& p) { p.jump = "bastion:0"; });

  SshProfile good = profile("example.com");
  good.user = "me@corp.example";
  good.jump = "me@bastion:2222,[::1]:22,other";
  good.identity = "~/.ssh/id_ed25519";
  CHECK(ssh_validate(good).isEmpty());
}

TEST_CASE("Ssh: command line", "[ssh]") {
  SshProfile p = profile("example.com");
  CHECK(ssh_arguments(p) == QStringList{"-a", "--", "example.com"});
  p.user = "me";
  p.port = 2222;
  p.identity = "/k/id";
  p.jump = "bastion";
  p.forward_agent = true;
  CHECK(ssh_arguments(p) == QStringList{"-A", "-p", "2222", "-l", "me", "-i", "/k/id", "-o",
                                        "IdentitiesOnly=yes", "-J", "bastion", "--",
                                        "example.com"});
  CHECK(p.target() == "me@example.com:2222");
  // A config alias is run as-is; the config file decides everything.
  p.from_config = true;
  CHECK(ssh_arguments(p) == QStringList{"--", "example.com"});
}

TEST_CASE("Ssh: saved connections are owner-only and hold known fields only", "[ssh]") {
  QTemporaryDir dir;
  const QString path = dir.filePath("state/ssh.json");
  REQUIRE(load_ssh_profiles(path));
  CHECK(load_ssh_profiles(path)->empty());

  SshProfile p = profile("example.com");
  p.user = "me";
  p.port = 2200;
  REQUIRE(save_ssh_profiles(path, {p}));
  const auto others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther |
                      QFileDevice::WriteOther;
  CHECK((QFile::permissions(path) & others) == 0);
  const auto loaded = load_ssh_profiles(path);
  REQUIRE(loaded);
  REQUIRE(loaded->size() == 1);
  CHECK(loaded->front().target() == "me@example.com:2200");
  CHECK_FALSE(loaded->front().forward_agent);
  CHECK_FALSE(loaded->front().remote_clipboard);

  // A permissive mode is repaired on load.
  REQUIRE(QFile::setPermissions(path, QFile::permissions(path) | others));
  REQUIRE(load_ssh_profiles(path));
  CHECK((QFile::permissions(path) & others) == 0);

  // A damaged file is reported rather than treated as empty (and replaced).
  write_file(path, "{ nope");
  QString error;
  CHECK_FALSE(load_ssh_profiles(path, &error));
  CHECK_FALSE(error.isEmpty());
}

TEST_CASE("Ssh: hosts listed from the ssh config", "[ssh]") {
  QTemporaryDir dir;
  REQUIRE(QDir(dir.path()).mkdir("conf.d"));
  write_file(dir.filePath("config"),
             "# comment\nInclude conf.d/*.conf\nHost web db # trailing\n  HostName 10.0.0.1\n"
             "  User secretuser\nHost *.internal !bad *\nhost=eq\nHost -oevil\n");
  write_file(dir.filePath("conf.d/a.conf"), "Host included web\nInclude config\n");
  const QStringList hosts = ssh_config_hosts(dir.path());
  for (const char* h : {"web", "db", "eq", "included"}) CHECK(hosts.contains(h));
  CHECK(hosts.size() == 4);
}

TEST_CASE("Ssh: session ignores the server's directory and is never restored", "[ssh]") {
  QTemporaryDir dir;
  const QString fake = dir.filePath("ssh");
  // Prints its arguments, claims a directory, tries to set the clipboard, then
  // waits for a line and fails like a dropped connection.
  write_file(fake,
             "#!/bin/sh\nprintf 'args:%s\\r\\n' \"$*\"\nprintf '\\033]7;file:///etc\\033\\\\'\n"
             "printf '\\033]52;c;aGk=\\033\\\\'\nread x\nexit 255\n");
  REQUIRE(QFile::setPermissions(fake, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

  Workspace ws;
  prism::pty::Profile shell;
  shell.shell = "/bin/sh";
  shell.args = {"-c", "read x"};
  ws.setDefaultProfile(shell);
  ws.newTab();
  SshProfile p = profile("secret-host.example");
  REQUIRE(ws.newSshTab(p, fake) == 1);
  Session* s = ws.activeSession();
  REQUIRE(s->isSsh());
  REQUIRE(wait_until([&] { return screen_text(*s).contains("args:-a -- secret-host.example"); }));
  QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
  CHECK(s->cwd().isEmpty());
  CHECK(s->lastCopiedText().isEmpty());
  CHECK(s->osc52Policy() == Session::Osc52Policy::Off);
  s->setOsc52Policy(Session::Osc52Policy::ReadWrite);
  CHECK(s->osc52Policy() == Session::Osc52Policy::Off);

  const QByteArray state = QJsonDocument(ws.saveState()).toJson();
  CHECK_FALSE(state.contains("secret-host"));
  CHECK(ws.saveState().value("tabs").toArray().size() == 1);

  s->write("\r");
  REQUIRE(wait_until([&] { return !s->isRunning(); }));
  REQUIRE(wait_until([&] { return screen_text(*s).contains("exited with code 255"); }));
  s->toggleConnection();
  REQUIRE(wait_until([&] { return s->isRunning(); }));
  s->toggleConnection();
  REQUIRE(wait_until([&] { return !s->isRunning(); }));
}

TEST_CASE("Ssh: child processes do not inherit other descriptors", "[ssh]") {
  QTemporaryDir dir;
  QFile secret(dir.filePath("secret"));
  REQUIRE(secret.open(QIODevice::WriteOnly));
  const int fd = ::fcntl(secret.handle(), F_DUPFD, 100);  // without close-on-exec
  REQUIRE(fd >= 100);
  Session s;
  prism::pty::Profile p;
  p.shell = "/bin/sh";
  p.args = {"-c", "if [ -e /proc/$$/fd/" + std::to_string(fd) +
                      " ]; then echo leaked; else echo clean; fi; read x"};
  s.start(p, 24, 80);
  REQUIRE(wait_until([&] { return screen_text(s).contains("clean"); }));
  ::close(fd);
}

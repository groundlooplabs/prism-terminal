// SPDX-License-Identifier: MIT
#include "prism/app/ipc.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>

#include <sys/stat.h>
#include <unistd.h>

namespace prism::app {

namespace {

QString sanitize_component(QString value) {
  if (value.isEmpty()) value = QStringLiteral("default");
  for (QChar& c : value) {
    if (!c.isLetterOrNumber() && c != QLatin1Char('-') && c != QLatin1Char('_')) {
      c = QLatin1Char('_');
    }
  }
  return value;
}

}  // namespace

QString default_ipc_socket_name() {
  const QString override_path = QString::fromLocal8Bit(qgetenv("PRISM_IPC_SOCKET")).trimmed();
  if (!override_path.isEmpty()) return override_path;
  QString runtime = QString::fromLocal8Bit(qgetenv("XDG_RUNTIME_DIR")).trimmed();
  if (runtime.isEmpty()) runtime = QStringLiteral("/tmp/prism-") + QString::number(::getuid());
  QString display = QString::fromLocal8Bit(qgetenv("WAYLAND_DISPLAY"));
  if (display.isEmpty()) display = QString::fromLocal8Bit(qgetenv("DISPLAY"));
  return runtime + QStringLiteral("/prism/ipc-") + sanitize_component(display);
}

IpcServer::IpcServer(QObject* parent) : QObject(parent) {
  server_ = new QLocalServer(this);
  server_->setSocketOptions(QLocalServer::UserAccessOption);
  connect(server_, &QLocalServer::newConnection, this, &IpcServer::onNewConnection);
}

IpcServer::~IpcServer() { close(); }

bool IpcServer::listen(const QString& socket_name, QString* error) {
  close();
  socket_name_ = socket_name.isEmpty() ? default_ipc_socket_name() : socket_name;
  const QFileInfo info(socket_name_);
  const QString dir = info.absolutePath();
  if (!dir.isEmpty() && !QDir().mkpath(dir)) {
    if (error != nullptr)
      *error = QStringLiteral("cannot create IPC socket directory: %1").arg(dir);
    return false;
  }
  // The socket directory must be private to us. With XDG_RUNTIME_DIR this is
  // already true; the /tmp fallback is world-writable territory, so refuse a
  // directory owned by someone else and tighten permissions on our own.
  if (!dir.isEmpty()) {
    struct stat st{};
    const QByteArray dir_path = QFile::encodeName(dir);
    if (::lstat(dir_path.constData(), &st) != 0 || !S_ISDIR(st.st_mode) ||
        st.st_uid != ::getuid()) {
      if (error != nullptr) {
        *error = QStringLiteral("IPC socket directory %1 is not a directory owned by you").arg(dir);
      }
      return false;
    }
    if ((st.st_mode & 077) != 0) (void)::chmod(dir_path.constData(), 0700);
  }
  // A previous crashed instance may have left a stale socket behind.
  if (info.exists()) QLocalServer::removeServer(socket_name_);
  if (!server_->listen(socket_name_)) {
    if (error != nullptr) {
      *error = QStringLiteral("cannot listen on %1: %2").arg(socket_name_, server_->errorString());
    }
    return false;
  }
  return true;
}

void IpcServer::close() {
  if (server_ != nullptr && server_->isListening()) server_->close();
  if (!socket_name_.isEmpty()) {
    QLocalServer::removeServer(socket_name_);
  }
}

bool IpcServer::isListening() const { return server_ != nullptr && server_->isListening(); }

void IpcServer::onNewConnection() {
  while (server_->hasPendingConnections()) {
    QLocalSocket* socket = server_->nextPendingConnection();
    if (socket == nullptr) continue;
    if (!socket->waitForReadyRead(500) && socket->bytesAvailable() == 0) {
      socket->disconnectFromServer();
      socket->deleteLater();
      continue;
    }
    QString command = QString::fromUtf8(socket->readAll()).trimmed();
    if (command.isEmpty()) command = QString::fromUtf8(socket->readLine()).trimmed();
    if (!command.isEmpty()) emit messageReceived(command);
    socket->write("ok\n");
    socket->flush();
    socket->disconnectFromServer();
    socket->deleteLater();
  }
}

bool sendIpcMessage(const QString& command, QString* error, int timeout_ms) {
  if (error != nullptr) error->clear();
  const QString name = default_ipc_socket_name();
  QLocalSocket socket;
  socket.connectToServer(name);
  if (!socket.waitForConnected(timeout_ms)) {
    if (error != nullptr) {
      *error = QStringLiteral("Prism is not running or IPC socket %1 is unavailable (%2)")
                   .arg(name, socket.errorString());
    }
    return false;
  }
  const QByteArray payload = command.trimmed().toUtf8() + '\n';
  socket.write(payload);
  if (!socket.waitForBytesWritten(timeout_ms)) {
    if (error != nullptr)
      *error = QStringLiteral("failed to send command: %1").arg(socket.errorString());
    socket.abort();
    return false;
  }
  socket.flush();
  socket.disconnectFromServer();
  return true;
}

}  // namespace prism::app

// SPDX-License-Identifier: MIT
// Prism app — single-instance local IPC for `prism msg <command>` (T7.2).
#pragma once

#include <QObject>
#include <QString>

class QLocalServer;

namespace prism::app {

/// Default Unix socket path: $PRISM_IPC_SOCKET when set, otherwise
/// $XDG_RUNTIME_DIR/prism/ipc-<display> (or /tmp/prism-<uid>/ipc-<display>).
QString default_ipc_socket_name();

/// Server side (primary GUI process): listens for one-line text commands.
class IpcServer : public QObject {
  Q_OBJECT
 public:
  explicit IpcServer(QObject* parent = nullptr);
  ~IpcServer() override;

  /// Start listening on `socket_name` (default_ipc_socket_name() when empty).
  bool listen(const QString& socket_name = QString(), QString* error = nullptr);
  void close();
  bool isListening() const;
  QString socketName() const { return socket_name_; }

 signals:
  void messageReceived(const QString& command);

 private:
  void onNewConnection();

  QLocalServer* server_ = nullptr;
  QString socket_name_;
};

/// Client side: send one command line to the running instance. Blocks up to
/// `timeout_ms` waiting for connect/write. Returns false and sets *error when
/// no server is listening or the write fails.
bool sendIpcMessage(const QString& command, QString* error = nullptr, int timeout_ms = 1500);

}  // namespace prism::app

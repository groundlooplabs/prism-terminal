// SPDX-License-Identifier: MIT
// Prism session — saved SSH connections and the `ssh` command line for them.
//
// Security model: Prism never sees a password, passphrase or private key. It
// runs the system OpenSSH client directly (no shell), which prompts on the
// pseudo-terminal itself. Only connection metadata is stored, in a file only
// the user can read, and every field is validated before it reaches argv.
#pragma once

#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

#include "prism/pty/process.hpp"

namespace prism::session {

struct SshProfile {
  QString name;      ///< Label in the connection list.
  QString host;      ///< Host name, address or ~/.ssh/config alias.
  QString user;      ///< Empty: ssh decides.
  int port = 0;      ///< 0: ssh decides.
  QString identity;  ///< Path of a private key file (never its contents).
  QString jump;      ///< Jump hosts, "[user@]host[:port],..." (ssh -J).
  bool forward_agent = false;
  bool remote_clipboard = false;  ///< Let the server set the clipboard (OSC 52).
  /// An alias from ~/.ssh/config: run `ssh <host>` and let the config decide.
  bool from_config = false;

  /// "user@host:port" with the parts that are set.
  QString target() const;
};

/// Empty when `profile` is safe to run, else the reason. The message never
/// repeats the rejected value, which may be a mistyped secret.
QString ssh_validate(const SshProfile& profile);

/// Arguments for `ssh` (without argv[0]). `profile` must pass ssh_validate().
QStringList ssh_arguments(const SshProfile& profile);

/// The ssh client from the absolute entries of $PATH, or empty.
QString find_ssh();

/// How to launch `profile` with the client at `ssh_path`.
pty::Profile ssh_launch(const SshProfile& profile, const QString& ssh_path);

/// Saved connections. A missing file is an empty list; nullopt means the file
/// exists but cannot be used, and it must then not be overwritten.
std::optional<std::vector<SshProfile>> load_ssh_profiles(const QString& path,
                                                         QString* error = nullptr);
/// Write the list atomically with owner-only permissions.
bool save_ssh_profiles(const QString& path, const std::vector<SshProfile>& profiles,
                       QString* error = nullptr);

/// Literal `Host` aliases in `ssh_dir`/config and the files it includes.
/// Nothing else from those files is returned.
QStringList ssh_config_hosts(const QString& ssh_dir);

}  // namespace prism::session

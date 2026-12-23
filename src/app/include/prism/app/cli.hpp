// SPDX-License-Identifier: MIT
// Prism app — command-line parsing and help text (PLAN.md T7.2).
#pragma once

#include <QString>
#include <QStringList>

namespace prism::app {

struct CliOptions {
  bool help = false;
  bool version = false;
  bool msg = false;           ///< `prism msg <command>`
  bool doctor = false;        ///< `prism doctor`
  QString message_command;    ///< e.g. "new-tab"
  QString profile;            ///< --profile (empty = default)
  bool has_profile = false;
  QStringList command;        ///< -e/--command argv, run instead of a shell
  bool has_command = false;
  QString working_directory;  ///< --working-directory
  bool has_working_directory = false;
  QString config_path;        ///< --config (empty = default)
  QString log_level;          ///< --log-level (empty = info)
  int omarchy = -1;           ///< -1 auto/config, 0 off (--no-omarchy), 1 on (--omarchy)
  QString error;              ///< non-empty for invalid invocations
};

/// Parse argv (no QApplication needed; suitable for --help/--version/msg).
CliOptions parse_cli(int argc, char** argv);
QString cli_help_text();
QString prism_version();

}  // namespace prism::app

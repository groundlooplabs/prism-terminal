// SPDX-License-Identifier: MIT
#include "prism/app/cli.hpp"

#include <QSet>

namespace prism::app {

QString prism_version() { return QStringLiteral("0.8.0"); }

QString cli_help_text() {
  return QStringLiteral(
             "Prism %1 — GPU-rendered terminal emulator with live theming\n"
             "\n"
             "Usage:\n"
             "  prism [OPTIONS]\n"
             "  prism -e <command> [args...]\n"
             "  prism doctor\n"
             "  prism msg <command>\n"
             "  prism --help | --version\n"
             "\n"
             "Options:\n"
             "  --profile <name>          Start with the named shell profile\n"
             "  -e, --command <cmd...>    Run cmd in the first terminal instead of a\n"
             "                            shell (everything after -e is the command)\n"
             "  --working-directory <dir> Start the terminal in this directory\n"
             "  --config <path>           Use an alternate prism.toml\n"
             "  --omarchy                 Follow Omarchy colors.toml and font (if available)\n"
             "  --no-omarchy              Disable Omarchy integration for this process\n"
             "  --log-level <level>       trace, debug, info, warning, error, critical, off\n"
             "  -h, --help                Show this help and exit\n"
             "  -V, --version             Show the version and exit\n"
             "\n"
             "Commands:\n"
             "  doctor                    Check fonts, shells, shell integration, config and "
             "display\n"
             "  msg <command>             Send a command to the running Prism instance\n"
             "\n"
             "Remote commands (prism msg <command>):\n"
             "  new-tab | tab.new         Open a new tab in the running Prism window\n"
             "  new-window | window.new   Open a new Prism window\n"
             "  toggle-settings           Open or close the settings panel\n"
             "  show                      Raise the running Prism window\n"
             "  <command-id>              Execute any built-in command id (e.g. pane.splitRight)\n"
             "\n"
             "Environment:\n"
             "  PRISM_IPC_SOCKET          Override the single-instance IPC socket path\n"
             "  PRISM_OMARCHY=1           Enable Omarchy integration\n"
             "  PRISM_OMARCHY_THEME       Override the Omarchy colors.toml path\n"
             "  PRISM_REDUCE_MOTION=1     Disable animations\n"
             "  PRISM_SHELL_INTEGRATION=0 Disable shell integration scripts in spawned shells\n"
             "  XDG_CONFIG_HOME, XDG_STATE_HOME, XDG_RUNTIME_DIR are honoured.\n"
             "\n"
             "Files:\n"
             "  ~/.config/prism/prism.toml\n"
             "  ~/.config/prism/themes/*.toml\n"
             "  $XDG_RUNTIME_DIR/prism/<session>/   per-session shell integration + theme\n")
      .arg(prism_version());
}

namespace {

bool valid_log_level(const QString& level) {
  static const QSet<QString> levels = {QStringLiteral("trace"),    QStringLiteral("debug"),
                                       QStringLiteral("info"),     QStringLiteral("warning"),
                                       QStringLiteral("warn"),     QStringLiteral("error"),
                                       QStringLiteral("critical"), QStringLiteral("off")};
  return levels.contains(level.toLower());
}

}  // namespace

CliOptions parse_cli(int argc, char** argv) {
  CliOptions out;
  QStringList positional;
  for (int i = 1; i < argc; ++i) {
    const QString arg = QString::fromLocal8Bit(argv[i]);
    if (arg == QLatin1String("--")) {
      for (++i; i < argc; ++i) positional << QString::fromLocal8Bit(argv[i]);
      break;
    }
    if (arg == QLatin1String("msg")) {
      // Everything after `msg` is the remote command.
      QStringList parts;
      for (int j = i + 1; j < argc; ++j) parts << QString::fromLocal8Bit(argv[j]);
      if (parts.isEmpty()) {
        out.error = QStringLiteral("msg requires a command (e.g. prism msg new-tab)");
        return out;
      }
      if (parts.size() == 1 &&
          (parts[0] == QLatin1String("--help") || parts[0] == QLatin1String("-h"))) {
        out.help = true;
        return out;
      }
      out.msg = true;
      out.message_command = parts.join(QLatin1Char(' ')).trimmed();
      return out;
    }
    if (arg == QLatin1String("-e") || arg == QLatin1String("--command")) {
      // Everything after -e is the command to run, verbatim (its flags are
      // not Prism options). This is the xdg-terminal-exec entry point.
      for (++i; i < argc; ++i) out.command << QString::fromLocal8Bit(argv[i]);
      if (out.command.isEmpty()) {
        out.error = QStringLiteral("-e requires a command (e.g. prism -e btop)");
        return out;
      }
      out.has_command = true;
      break;
    }
    if (arg == QLatin1String("-h") || arg == QLatin1String("--help")) {
      out.help = true;
      continue;
    }
    if (arg == QLatin1String("-V") || arg == QLatin1String("--version")) {
      out.version = true;
      continue;
    }
    if (arg == QLatin1String("--omarchy")) {
      if (out.omarchy == 0) {
        out.error = QStringLiteral("--omarchy and --no-omarchy are mutually exclusive");
        return out;
      }
      out.omarchy = 1;
      continue;
    }
    if (arg == QLatin1String("--no-omarchy")) {
      if (out.omarchy == 1) {
        out.error = QStringLiteral("--omarchy and --no-omarchy are mutually exclusive");
        return out;
      }
      out.omarchy = 0;
      continue;
    }
    auto take_value = [&](const QString& name, const QString& inline_value, bool has_inline,
                          QString* target) -> bool {
      QString value = inline_value;
      if (!has_inline) {
        if (i + 1 >= argc) {
          out.error = QStringLiteral("%1 requires a value").arg(name);
          return false;
        }
        value = QString::fromLocal8Bit(argv[++i]);
      }
      if (value.isEmpty()) {
        out.error = QStringLiteral("%1 requires a non-empty value").arg(name);
        return false;
      }
      *target = value;
      return true;
    };

    QString name = arg;
    QString inline_value;
    bool has_inline = false;
    const int eq = arg.indexOf(QLatin1Char('='));
    if (arg.startsWith(QLatin1String("--")) && eq > 0) {
      name = arg.left(eq);
      inline_value = arg.mid(eq + 1);
      has_inline = true;
    }
    if (name == QLatin1String("--profile")) {
      if (!take_value(name, inline_value, has_inline, &out.profile)) return out;
      out.has_profile = true;
      continue;
    }
    if (name == QLatin1String("--command")) {
      // --command=<prog> form: prog plus any remaining argv is the command.
      if (inline_value.isEmpty()) {
        out.error = QStringLiteral("--command requires a non-empty value");
        return out;
      }
      out.command << inline_value;
      for (++i; i < argc; ++i) out.command << QString::fromLocal8Bit(argv[i]);
      out.has_command = true;
      break;
    }
    if (name == QLatin1String("--working-directory")) {
      if (!take_value(name, inline_value, has_inline, &out.working_directory)) return out;
      out.has_working_directory = true;
      continue;
    }
    if (name == QLatin1String("--config")) {
      if (!take_value(name, inline_value, has_inline, &out.config_path)) return out;
      continue;
    }
    if (name == QLatin1String("--log-level")) {
      if (!take_value(name, inline_value, has_inline, &out.log_level)) return out;
      out.log_level = out.log_level.toLower();
      if (!valid_log_level(out.log_level)) {
        out.error = QStringLiteral(
                        "invalid --log-level '%1' (expected trace, debug, info, "
                        "warning, error, critical or off)")
                        .arg(out.log_level);
        return out;
      }
      continue;
    }
    if (arg.startsWith(QLatin1Char('-'))) {
      out.error = QStringLiteral("unknown option: %1").arg(arg);
      return out;
    }
    positional << arg;
  }
  if (out.has_command && !positional.isEmpty()) {
    out.error = QStringLiteral("unexpected argument: %1").arg(positional.join(QLatin1Char(' ')));
    return out;
  }
  if (!positional.isEmpty()) {
    if (positional.size() == 1 && positional[0] == QLatin1String("doctor")) {
      out.doctor = true;
      return out;
    }
    if (positional.size() == 1 && positional[0] == QLatin1String("msg")) {
      out.error = QStringLiteral("msg requires a command (e.g. prism msg new-tab)");
    } else {
      out.error = QStringLiteral("unexpected argument: %1").arg(positional.join(QLatin1Char(' ')));
    }
    return out;
  }
  return out;
}

}  // namespace prism::app

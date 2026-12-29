// SPDX-License-Identifier: MIT
// Prism — application entry point (shell, shell integration/profiles,
// config/theme, motion/accessibility, Omarchy integration and CLI/IPC).
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQuickStyle>
#include <QQuickView>
#include <QSignalBlocker>
#include <QStandardPaths>

#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>

#include "prism/app/app_controller.hpp"
#include "prism/app/cli.hpp"
#include "prism/app/crash.hpp"
#include "prism/app/doctor.hpp"
#include "prism/app/ipc.hpp"
#include "prism/app/logging.hpp"
#include "prism/app/motion.hpp"
#include "prism/app/omarchy.hpp"
#include "prism/app/settings_controller.hpp"
#include "prism/config/config.hpp"
#include "prism/pty/process.hpp"
#include "prism/render/terminal_view.hpp"
#include "prism/session/profiles.hpp"
#include "prism/session/workspace.hpp"
#include "prism/theme/theme.hpp"

static void initQmlResources() { Q_INIT_RESOURCE(prism_qml); }

namespace {

void print_cli_error(const QString& error) {
  std::fprintf(stderr, "prism: %s\n\n%s", error.toLocal8Bit().constData(),
               prism::app::cli_help_text().toLocal8Bit().constData());
}

/// Build the spawn profile for `-e <command...>`: execute the program
/// directly (no shell), inheriting only the resolved working directory.
prism::pty::Profile command_profile(const QStringList& command, const std::string& cwd) {
  prism::pty::Profile profile;
  profile.shell = command.first().toStdString();
  for (int i = 1; i < command.size(); ++i) {
    profile.args.push_back(command.at(i).toStdString());
  }
  profile.login_shell = false;
  profile.cwd = cwd;
  return profile;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace prism::app;

  const CliOptions cli = parse_cli(argc, argv);
  if (!cli.error.isEmpty()) {
    print_cli_error(cli.error);
    return 2;
  }
  if (cli.help) {
    std::fputs(cli_help_text().toLocal8Bit().constData(), stdout);
    return 0;
  }
  if (cli.version) {
    std::printf("prism %s\n", prism_version().toLocal8Bit().constData());
    return 0;
  }
  if (cli.doctor) {
    QCoreApplication core(argc, argv);
    install_logging(cli.log_level);
    const DoctorReport report = run_doctor();
    std::fputs(format_doctor_report(report).c_str(), stdout);
    return report.failed() ? 1 : 0;
  }
  if (cli.msg) {
    QCoreApplication core(argc, argv);
    QString ipc_error;
    if (!sendIpcMessage(cli.message_command, &ipc_error)) {
      std::fprintf(stderr, "prism: %s\n", ipc_error.toLocal8Bit().constData());
      return 1;
    }
    return 0;
  }

  install_logging(cli.log_level);
  install_crash_handler();
  QGuiApplication app(argc, argv);
  qDebug("Prism %s starting (platform=%s, log-level=%s)", prism_version().toLocal8Bit().constData(),
         QGuiApplication::platformName().toLocal8Bit().constData(),
         log_level_name(current_log_level()).toLocal8Bit().constData());
  QGuiApplication::setApplicationName(QStringLiteral("Prism"));
  QGuiApplication::setApplicationVersion(prism_version());
  QGuiApplication::setOrganizationName(QStringLiteral("Prism"));
  QGuiApplication::setDesktopFileName(QStringLiteral("prism"));
  QGuiApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("prism")));

  initQmlResources();
  QQuickStyle::setStyle(QStringLiteral("Basic"));
  prism::render::registerQmlTypes();
  prism::app::registerMotionQmlType();

  prism::config::ConfigStore config_store;
  if (!config_store.loadFile(cli.config_path)) {
    for (const auto& e : config_store.errors()) {
      qWarning().noquote() << "Prism config:" << QString::fromStdString(e);
    }
  }

  // Optional Omarchy integration: config `[omarchy] enabled = true`,
  // PRISM_OMARCHY=1, or --omarchy / --no-omarchy, with PRISM_OMARCHY_THEME
  // overriding the colors.toml path.
  prism::app::OmarchyIntegration omarchy;
  auto omarchy_requested = [&]() {
    if (cli.omarchy == 1) return true;
    if (cli.omarchy == 0) return false;
    return config_store.config().omarchy.enabled || OmarchyIntegration::envEnabled();
  };
  omarchy.setEnabled(omarchy_requested());

  auto resolve_app_profile =
      [&](const prism::config::Config& cfg,
          std::string* error) -> std::optional<prism::session::ResolvedProfile> {
    auto resolved = prism::session::resolve_profile(
        cfg, cli.has_profile ? cli.profile.toStdString() : std::string(), error);
    if (!resolved.has_value()) return std::nullopt;
    if (cli.has_working_directory) {
      std::error_code ec;
      const std::string cwd = cli.working_directory.toStdString();
      if (!std::filesystem::is_directory(cwd, ec)) {
        if (error != nullptr) *error = "working directory does not exist: " + cwd;
        return std::nullopt;
      }
      resolved->pty.cwd = cwd;
    }
    return resolved;
  };

  // Validate CLI profile / working directory before creating the UI.
  {
    std::string cli_error;
    if (!resolve_app_profile(config_store.config(), &cli_error).has_value()) {
      std::fprintf(stderr, "prism: %s\n", cli_error.c_str());
      return 2;
    }
  }
  // Validate the -e command up front so a typo fails fast on stderr instead
  // of opening a window whose only pane dies immediately.
  if (cli.has_command) {
    const QString program = cli.command.first();
    const bool found = program.contains(QLatin1Char('/'))
                           ? QFileInfo(program).isExecutable()
                           : !QStandardPaths::findExecutable(program).isEmpty();
    if (!found) {
      std::fprintf(stderr, "prism: command not found or not executable: %s\n",
                   program.toLocal8Bit().constData());
      return 2;
    }
  }

  prism::session::Workspace workspace;
  std::uint64_t theme_serial = 1;

  auto resolve_current_theme = [&](const prism::config::Config& cfg) {
    if (omarchy.isEnabled() && omarchy.theme().has_value()) return *omarchy.theme();
    auto resolved = resolve_app_profile(cfg, nullptr);
    const std::string theme_name = resolved ? resolved->theme : cfg.appearance.theme;
    return prism::theme::find_theme(theme_name).value_or(prism::theme::Theme::default_dark());
  };
  auto resolved_font_family = [&](const prism::config::Config& cfg,
                                  const prism::session::ResolvedProfile& resolved) {
    if (omarchy.isEnabled() && resolved.font_family == "monospace" &&
        !omarchy.fontFamily().isEmpty()) {
      return omarchy.fontFamily();
    }
    return QString::fromStdString(resolved.font_family.empty() ? cfg.appearance.font_family
                                                               : resolved.font_family);
  };
  prism::app::AppController* windows = nullptr;  // set once the controller exists
  auto apply_session_settings = [&](std::uint64_t serial) {
    const auto& cfg = config_store.config();
    auto resolved = resolve_app_profile(cfg, nullptr);
    if (resolved) workspace.setDefaultProfile(resolved->pty);
    prism::session::ShellIntegrationSettings settings;
    settings.enabled = cfg.shell.integration;
    settings.respect_user_env = cfg.shell.respect_user_env;
    settings.theme = resolve_current_theme(cfg);
    settings.theme_serial = serial;
    workspace.applyShellIntegration(settings);
    if (windows != nullptr) {
      for (prism::session::Workspace* ws : windows->workspaces()) {
        if (ws == &workspace) continue;
        if (resolved) ws->setDefaultProfile(resolved->pty);
        ws->applyShellIntegration(settings);
      }
    }
    return resolved;
  };

  // Initial profile/integration must be in place before sessions are created
  // (including sessions restored from the saved state).
  prism::app::Motion::instance().setConfigReduceMotion(
      config_store.config().appearance.reduce_motion);
  apply_session_settings(theme_serial);

  // `-e <command...>`: the first tab runs the command instead of a shell.
  // apply_config() below re-points the default profile at the configured
  // shell profile, so later tabs/splits open shells as usual.
  if (cli.has_command) {
    std::string command_error;
    if (auto base = resolve_app_profile(config_store.config(), &command_error)) {
      workspace.setDefaultProfile(command_profile(cli.command, base->pty.cwd));
    }
  }

  const QString state_path = prism::session::Workspace::defaultStatePath();
  const bool explicit_session = cli.has_profile || cli.has_working_directory || cli.has_command;
  bool restored = false;
  if (!explicit_session && QFile::exists(state_path)) {
    restored = workspace.restoreFromFile(state_path) && workspace.tabCount() > 0;
  }
  if (!restored) workspace.newTab();

  prism::app::AppController controller(&workspace);
  windows = &controller;
  prism::app::SettingsController settings_controller(&config_store);
  controller.setSettingsController(&settings_controller);

  auto apply_config = [&]() {
    const auto& cfg = config_store.config();
    prism::app::Motion::instance().setConfigReduceMotion(cfg.appearance.reduce_motion);
    const auto resolved = apply_session_settings(theme_serial);
    controller.setTheme(resolve_current_theme(cfg));
    const QString family = resolved ? resolved_font_family(cfg, *resolved)
                                    : QString::fromStdString(cfg.appearance.font_family);
    controller.setTerminalAppearance(
        family, resolved ? resolved->font_size : cfg.appearance.font_size,
        cfg.appearance.line_height, cfg.appearance.ligatures, cfg.appearance.padding);
    controller.setWindowAppearance(cfg.appearance.opacity, cfg.appearance.blur);
    controller.setBackgroundOpacity(cfg.appearance.background_opacity);
    controller.setUiScale(cfg.appearance.ui_scale);
    controller.setTerminalSettings(
        cfg.terminal.scrollback_lines, QString::fromStdString(cfg.terminal.cursor_shape),
        cfg.terminal.cursor_blink, cfg.terminal.copy_on_select, cfg.terminal.bell);
    controller.setConfirmMultilinePaste(cfg.terminal.confirm_multiline_paste);
    controller.setKeybindings(prism::config::build_keybindings(cfg));
  };
  apply_config();

  // Omarchy theme/font changes apply live with a new shell theme serial.
  QObject::connect(&omarchy, &OmarchyIntegration::themeChanged, &app, [&]() {
    ++theme_serial;
    apply_config();
  });
  QObject::connect(&omarchy, &OmarchyIntegration::fontFamilyChanged, &app,
                   [&]() { apply_config(); });

  // Live config reload: keybindings, appearance, Omarchy toggle and shell theme.
  QObject::connect(&config_store, &prism::config::ConfigStore::configChanged, &app, [&]() {
    if (omarchy.isEnabled() != omarchy_requested()) {
      const QSignalBlocker blocker(&omarchy);
      omarchy.setEnabled(omarchy_requested());
    }
    ++theme_serial;
    apply_config();
  });

  controller.setWindowStatePath(
      QFileInfo(state_path).dir().filePath(QStringLiteral("window.json")));

  controller.setSerialStatePath(
      QFileInfo(state_path).dir().filePath(QStringLiteral("serial.json")));

  controller.setSshStatePath(QFileInfo(state_path).dir().filePath(QStringLiteral("ssh.json")));
  controller.setSshConfigDir(QDir::homePath() + QStringLiteral("/.ssh"));

  QQuickView* view = controller.createWindowForWorkspace(&workspace, true);
  if (view == nullptr) return 1;

  // Single-instance IPC for `prism msg <command>`.
  IpcServer ipc_server;
  QString ipc_error;
  if (!ipc_server.listen(QString(), &ipc_error)) {
    qWarning().noquote() << "Prism IPC:" << ipc_error;
  }
  QObject::connect(&ipc_server, &IpcServer::messageReceived, &app, [&](const QString& raw_command) {
    QString command = raw_command.trimmed();
    if (command.isEmpty()) return;
    if (command == QLatin1String("new-tab")) command = QStringLiteral("tab.new");
    else if (command == QLatin1String("new-window")) command = QStringLiteral("window.new");
    else if (command == QLatin1String("toggle-settings")) command = QStringLiteral("settings.open");
    else if (command == QLatin1String("show")) {
      for (QQuickView* window : controller.windows()) {
        if (window == nullptr) continue;
        window->show();
        window->raise();
        window->requestActivate();
      }
      return;
    }
    bool known = false;
    for (const auto& info : prism::config::Keybindings::builtin_commands()) {
      if (command == QString::fromStdString(info.id)) {
        known = true;
        break;
      }
    }
    if (known) {
      controller.executeCommand(command);
    } else {
      qWarning().noquote() << "Prism IPC: unknown command" << command;
    }
  });

  QObject::connect(&controller, &prism::app::AppController::quitRequested, &app,
                   &QCoreApplication::quit, Qt::QueuedConnection);
  QObject::connect(&app, &QCoreApplication::aboutToQuit, &app,
                   [&workspace, &controller, state_path]() {
                     (void)workspace.saveToFile(state_path);
                     controller.saveWindowState();
                   });

  return app.exec();
}

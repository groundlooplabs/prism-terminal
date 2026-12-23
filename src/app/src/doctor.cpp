// SPDX-License-Identifier: MIT
#include "prism/app/doctor.hpp"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <unistd.h>

#include <algorithm>
#include <array>
#include <sstream>
#include <string>

#include "prism/app/omarchy.hpp"
#include "prism/config/config.hpp"
#include "prism/pty/process.hpp"
#include "prism/shellint/launcher.hpp"
#include "prism/theme/theme.hpp"

namespace prism::app {

namespace {

QString env_text(const char* name) {
  return QString::fromLocal8Bit(qgetenv(name)).trimmed();
}

struct ProcessResult {
  bool started = false;
  bool finished = false;
  int exit_code = -1;
  QString out;
};

ProcessResult run_capture(const QString& program, const QStringList& args, int timeout_ms = 1500) {
  ProcessResult result;
  QProcess proc;
  proc.start(program, args);
  if (!proc.waitForStarted(500)) return result;
  result.started = true;
  if (!proc.waitForFinished(timeout_ms)) {
    proc.kill();
    proc.waitForFinished(200);
    return result;
  }
  result.finished = proc.exitStatus() == QProcess::NormalExit;
  result.exit_code = proc.exitCode();
  result.out = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
  return result;
}

QString fc_match_family(const QString& query) {
  const auto r = run_capture(QStringLiteral("fc-match"), {query, QStringLiteral("-f"),
                                                         QStringLiteral("%{family}")});
  if (!r.finished || r.exit_code != 0 || r.out.isEmpty()) return {};
  return r.out.section(QLatin1Char('\n'), 0, 0).section(QLatin1Char(','), 0, 0).trimmed();
}

void add(DoctorReport& report, const char* name, CheckStatus status, std::string detail) {
  report.checks.push_back({name, status, std::move(detail)});
}

std::string shell_base(const std::string& path) {
  const auto slash = path.find_last_of('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

}  // namespace

int DoctorReport::ok_count() const {
  int n = 0;
  for (const auto& c : checks) if (c.status == CheckStatus::Ok) ++n;
  return n;
}
int DoctorReport::warn_count() const {
  int n = 0;
  for (const auto& c : checks) if (c.status == CheckStatus::Warn) ++n;
  return n;
}
int DoctorReport::fail_count() const {
  int n = 0;
  for (const auto& c : checks) if (c.status == CheckStatus::Fail) ++n;
  return n;
}

DoctorReport run_doctor() {
  DoctorReport report;

  // ------------------------------------------------------------------ fonts
  const QString mono = fc_match_family(QStringLiteral("monospace"));
  if (mono.isEmpty()) {
    add(report, "fonts.monospace", CheckStatus::Fail,
        "fc-match monospace failed (fontconfig / fc-match not available?)");
  } else {
    const auto file = run_capture(QStringLiteral("fc-match"),
                                  {QStringLiteral("monospace"), QStringLiteral("-f"),
                                   QStringLiteral("%{file}")});
    const bool file_exists = !file.out.isEmpty() && QFileInfo::exists(file.out);
    add(report, "fonts.monospace",
        file_exists ? CheckStatus::Ok : CheckStatus::Warn,
        "monospace -> " + mono.toStdString() +
            (file_exists ? " (" + file.out.toStdString() + ")"
                         : " (file path could not be verified)"));
  }
  const QString cjk = fc_match_family(QStringLiteral("monospace:charset=4e2d"));
  add(report, "fonts.cjk-fallback", cjk.isEmpty() ? CheckStatus::Warn : CheckStatus::Ok,
      cjk.isEmpty() ? "no font matched for CJK glyph U+4E2D (fallback may show boxes)"
                    : "U+4E2D fallback -> " + cjk.toStdString());
  const QString emoji = fc_match_family(QStringLiteral("monospace:charset=1f600"));
  add(report, "fonts.emoji-fallback", emoji.isEmpty() ? CheckStatus::Warn : CheckStatus::Ok,
      emoji.isEmpty() ? "no font matched for emoji U+1F600 (fallback may show boxes)"
                      : "U+1F600 fallback -> " + emoji.toStdString());

  // ----------------------------------------------------------------- shells
  const std::vector<std::string> shells = prism::pty::available_shells();
  if (shells.empty()) {
    add(report, "shells.available", CheckStatus::Fail,
        "no shells found in /etc/shells (or none are executable)");
  } else {
    std::string list;
    for (std::size_t i = 0; i < shells.size(); ++i) {
      if (i != 0) list += ", ";
      list += shells[i];
    }
    add(report, "shells.available", CheckStatus::Ok,
        std::to_string(shells.size()) + " shell(s): " + list);
  }
  const std::string def = prism::pty::default_shell();
  const bool def_ok = !def.empty() && ::access(def.c_str(), X_OK) == 0;
  add(report, "shells.default", def_ok ? CheckStatus::Ok : CheckStatus::Fail,
      def.empty() ? "could not determine a default shell"
                  : def + (def_ok ? " (executable)" : " (not executable)"));
  for (const char* name : {"bash", "zsh", "fish"}) {
    std::string found;
    for (const auto& s : shells) {
      if (shell_base(s) == name) found = s;
    }
    const std::string check_name = std::string("shells.") + name;
    if (found.empty()) {
      add(report, check_name.c_str(), CheckStatus::Warn,
          std::string(name) + " not found in /etc/shells (optional)");
    } else {
      add(report, check_name.c_str(), CheckStatus::Ok, found);
    }
  }

  // -------------------------------------------------------------- integration
  QTemporaryDir temp;
  const bool have_temp = temp.isValid();
  std::vector<std::string> checked_integration;
  for (const auto& shell : shells) {
    const auto kind = prism::shellint::detect_shell(shell);
    if (kind == prism::shellint::ShellKind::Other) continue;
    if (std::find(checked_integration.begin(), checked_integration.end(), shell_base(shell)) !=
        checked_integration.end()) {
      continue;
    }
    checked_integration.push_back(shell_base(shell));
    const std::string name =
        "integration." + shell_base(shell);
    if (!have_temp) {
      add(report, name.c_str(), CheckStatus::Fail, "cannot create temporary directory");
      continue;
    }
    prism::pty::Profile profile;
    profile.shell = shell;
    prism::shellint::LaunchOptions options;
    options.enabled = true;
    options.theme_serial = 1;
    options.session_key = "doctor-" + shell_base(shell);
    options.runtime_base = (temp.path() + QStringLiteral("/runtime")).toStdString();
    const prism::theme::Theme theme = prism::theme::Theme::default_dark();
    const auto prepared = prism::shellint::prepare_launch(profile, &theme, options);
    const bool script_ok = !prism::shellint::script_source(kind).empty();
    const bool files_ok = prepared.integrated &&
                          (!prepared.profile.args.empty() || !prepared.profile.env.empty());
    const bool theme_ok = !prepared.theme_file.empty() &&
                          QFileInfo::exists(QString::fromStdString(prepared.theme_file));
    if (prepared.integrated && script_ok && files_ok && theme_ok) {
      add(report, name.c_str(), CheckStatus::Ok,
          "launcher injected integration + live theme files for " + shell);
    } else {
      add(report, name.c_str(), CheckStatus::Fail,
          "shell integration preparation failed for " + shell);
    }
  }
  add(report, "integration.scripts",
      prism::shellint::script_source(prism::shellint::ShellKind::Bash).empty() ||
              prism::shellint::script_source(prism::shellint::ShellKind::Zsh).empty() ||
              prism::shellint::script_source(prism::shellint::ShellKind::Fish).empty()
          ? CheckStatus::Fail
          : CheckStatus::Ok,
      "embedded bash/zsh/fish scripts present");

  // ----------------------------------------------------------------- config
  const auto cfg_path = prism::config::default_config_path();
  QString cfg_err;
  const auto cfg = prism::config::load_config_file(cfg_path, true, &cfg_err);
  if (!cfg.has_value()) {
    add(report, "config.load", CheckStatus::Warn,
        "cannot read " + cfg_path.toStdString() + ": " + cfg_err.toStdString());
  } else if (!cfg->ok()) {
    std::string errs;
    for (const auto& e : cfg->errors) {
      if (!errs.empty()) errs += "; ";
      errs += e;
    }
    add(report, "config.valid", CheckStatus::Fail,
        cfg_path.toStdString() + ": " + errs);
  } else {
    add(report, "config.valid", CheckStatus::Ok,
        cfg_path.toStdString() + " (" + std::to_string(cfg->config.profiles.size()) +
            " profile(s)" +
            (cfg->warnings.empty() ? "" : ", " + std::to_string(cfg->warnings.size()) +
                                           std::string(" warning(s)")) +
            ")");
  }

  // ---------------------------------------------------------------- display
  const QString platform = env_text("QT_QPA_PLATFORM");
  const QString wayland = env_text("WAYLAND_DISPLAY");
  const QString display = env_text("DISPLAY");
  const bool is_wayland = platform.startsWith(QStringLiteral("wayland")) ||
                          (platform.isEmpty() && !wayland.isEmpty());
  if (!platform.isEmpty() && !is_wayland && !platform.startsWith(QStringLiteral("xcb"))) {
    add(report, "display.session", CheckStatus::Ok,
        "headless/test platform QT_QPA_PLATFORM=" + platform.toStdString());
  } else if (is_wayland) {
    add(report, "display.session", CheckStatus::Ok,
        "Wayland (WAYLAND_DISPLAY=" + wayland.toStdString() + ")");
  } else if (!display.isEmpty()) {
    add(report, "display.session", CheckStatus::Ok,
        "X11 (DISPLAY=" + display.toStdString() + ")");
  } else {
    add(report, "display.session", CheckStatus::Warn,
        "no Wayland/X11 display environment detected (set WAYLAND_DISPLAY/DISPLAY or "
        "QT_QPA_PLATFORM)");
  }

  QString runtime = env_text("XDG_RUNTIME_DIR");
  if (runtime.isEmpty()) {
    add(report, "wayland.runtime-dir", CheckStatus::Warn,
        "XDG_RUNTIME_DIR is not set (shell runtime files fall back to /tmp/prism-<uid>)");
  } else {
    const QFileInfo rt(runtime);
    const bool ok = rt.exists() && rt.isDir() && ::access(runtime.toLocal8Bit().constData(), W_OK) == 0;
    add(report, "wayland.runtime-dir", ok ? CheckStatus::Ok : CheckStatus::Warn,
        runtime.toStdString() + (ok ? " (exists, writable)" : " (missing or not writable)"));
  }

  const QString desktop = env_text("XDG_CURRENT_DESKTOP");
  const QString hypr_sig = env_text("HYPRLAND_INSTANCE_SIGNATURE");
  const QString session_type = env_text("XDG_SESSION_TYPE");
  if (!hypr_sig.isEmpty() || desktop.contains(QStringLiteral("Hyprland"), Qt::CaseInsensitive)) {
    add(report, "wayland.compositor", CheckStatus::Ok,
        "Hyprland detected (blur/opacity/rounding window rules use class prism)");
  } else if (!desktop.isEmpty()) {
    add(report, "wayland.compositor", CheckStatus::Ok,
        "desktop=" + desktop.toStdString() +
            (session_type.isEmpty() ? "" : " session=" + session_type.toStdString()));
  } else {
    add(report, "wayland.compositor", CheckStatus::Warn,
        "compositor unknown (XDG_CURRENT_DESKTOP unset); blur hints may require manual rules");
  }

  if (is_wayland && !wayland.isEmpty() && !runtime.isEmpty()) {
    const QString socket = runtime + QLatin1Char('/') + wayland;
    add(report, "wayland.display-socket", QFileInfo::exists(socket) ? CheckStatus::Ok
                                                                     : CheckStatus::Warn,
        socket.toStdString() +
            (QFileInfo::exists(socket) ? " (connected compositor socket present)"
                                       : " (socket not found)"));
  }

  // --------------------------------------------------------------- Omarchy
  const QString omarchy_file = OmarchyIntegration::locateThemeFile();
  add(report, "omarchy.theme", CheckStatus::Ok,
      omarchy_file.isEmpty()
          ? "Omarchy theme not found (optional integration disabled/unavailable)"
          : "found " + omarchy_file.toStdString());

  return report;
}

std::string format_doctor_report(const DoctorReport& report) {
  std::ostringstream out;
  out << "Prism doctor\n";
  for (const auto& c : report.checks) {
    const char* tag = "[ OK ]";
    if (c.status == CheckStatus::Warn) tag = "[WARN]";
    if (c.status == CheckStatus::Fail) tag = "[FAIL]";
    out << tag << " " << c.name << ": " << c.detail << "\n";
  }
  out << "\nResult: " << report.ok_count() << " ok, " << report.warn_count() << " warning(s), "
      << report.fail_count() << " failure(s)\n";
  return out.str();
}

}  // namespace prism::app

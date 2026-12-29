// SPDX-License-Identifier: MIT
#include "prism/app/app_controller.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QQmlContext>
#include <QQuickView>
#include <QSaveFile>
#include <QSurfaceFormat>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "prism/app/settings_controller.hpp"
#include "prism/app/window_effects.hpp"
#include "prism/config/command_palette.hpp"
#include "prism/pty/serial.hpp"
#include "prism/session/ssh.hpp"

namespace prism::app {

namespace {

std::optional<config::KeyChord> chord_from_event(const QKeyEvent* event) {
  config::KeyChord chord;
  const Qt::KeyboardModifiers mods = event->modifiers();
  chord.ctrl = mods.testFlag(Qt::ControlModifier);
  chord.alt = mods.testFlag(Qt::AltModifier);
  chord.meta = mods.testFlag(Qt::MetaModifier);
  chord.shift = mods.testFlag(Qt::ShiftModifier);
  const int key = event->key();
  if (key >= Qt::Key_A && key <= Qt::Key_Z) {
    chord.key = std::string(1, static_cast<char>('A' + (key - Qt::Key_A)));
  } else if (key >= Qt::Key_0 && key <= Qt::Key_9) {
    chord.key = std::string(1, static_cast<char>('0' + (key - Qt::Key_0)));
  } else if (key >= Qt::Key_F1 && key <= Qt::Key_F24) {
    chord.key = "F" + std::to_string(key - Qt::Key_F1 + 1);
  } else {
    switch (key) {
      case Qt::Key_Tab:
      case Qt::Key_Backtab: chord.key = "Tab"; break;
      case Qt::Key_Return:
      case Qt::Key_Enter: chord.key = "Enter"; break;
      case Qt::Key_Escape: chord.key = "Escape"; break;
      case Qt::Key_Space: chord.key = "Space"; break;
      case Qt::Key_Backspace: chord.key = "Backspace"; break;
      case Qt::Key_Delete: chord.key = "Delete"; break;
      case Qt::Key_Insert: chord.key = "Insert"; break;
      case Qt::Key_Home: chord.key = "Home"; break;
      case Qt::Key_End: chord.key = "End"; break;
      case Qt::Key_PageUp: chord.key = "PageUp"; break;
      case Qt::Key_PageDown: chord.key = "PageDown"; break;
      case Qt::Key_Up: chord.key = "Up"; break;
      case Qt::Key_Down: chord.key = "Down"; break;
      case Qt::Key_Left: chord.key = "Left"; break;
      case Qt::Key_Right: chord.key = "Right"; break;
      case Qt::Key_Plus: chord.key = "Plus"; break;
      case Qt::Key_Minus: chord.key = "Minus"; break;
      case Qt::Key_Comma: chord.key = "Comma"; break;
      case Qt::Key_Period: chord.key = "Period"; break;
      case Qt::Key_Slash: chord.key = "Slash"; break;
      case Qt::Key_Backslash: chord.key = "Backslash"; break;
      case Qt::Key_Semicolon: chord.key = "Semicolon"; break;
      case Qt::Key_Apostrophe: chord.key = "Quote"; break;
      case Qt::Key_QuoteLeft: chord.key = "Backquote"; break;
      case Qt::Key_BracketLeft: chord.key = "BracketLeft"; break;
      case Qt::Key_BracketRight: chord.key = "BracketRight"; break;
      case Qt::Key_Equal: chord.key = "Equal"; break;
      default: return std::nullopt;
    }
  }
  return chord;
}

}  // namespace

AppController::AppController(session::Workspace* workspace, QObject* parent)
    : QObject(parent), workspace_(workspace), keybindings_(config::Keybindings::withDefaults()) {
  chord_timer_ = new QTimer(this);
  chord_timer_->setSingleShot(true);
  connect(chord_timer_, &QTimer::timeout, this, [this]() { clearPendingChords(); });
}

AppController::~AppController() {
  // Detach from windows before deleting them so the destroyed handler does not
  // mutate windows_ while we iterate.
  for (auto& entry : windows_) {
    if (entry.view) {
      entry.view->disconnect(this);
      entry.view->removeEventFilter(this);
      QObject::disconnect(entry.view, nullptr, this, nullptr);
      delete entry.view.data();
    }
  }
  windows_.clear();
}

void AppController::installOnWindow(QWindow* window) {
  if (window == nullptr) return;
  window->installEventFilter(this);
}

bool AppController::eventFilter(QObject* watched, QEvent* event) {
  // Using a window makes it the one that commands apply to.
  if (event->type() == QEvent::KeyPress || event->type() == QEvent::MouseButtonPress ||
      event->type() == QEvent::FocusIn) {
    for (const auto& entry : windows_) {
      if (entry.view.data() == watched) setCurrentWorkspace(entry.workspace.data());
    }
  }
  if (event->type() == QEvent::KeyPress) {
    auto* key_event = static_cast<QKeyEvent*>(event);
    if (handleKeyEvent(key_event)) return true;
  } else if (event->type() == QEvent::Resize || event->type() == QEvent::WindowStateChange) {
    // Hidden windows are still being set up; their size is not the user's.
    if (auto* window = qobject_cast<QWindow*>(watched); window != nullptr && window->isVisible()) {
      trackWindowGeometry(window);
    }
  } else if (event->type() == QEvent::Close) {
    for (auto& entry : windows_) {
      if (entry.view.data() == watched) {
        saveWindowState();
        // Delete-on-close for QWindow-backed views (QWindow has no
        // WA_DeleteOnClose): schedule a queued delete so the close completes.
        QMetaObject::invokeMethod(watched, "deleteLater", Qt::QueuedConnection);
        break;
      }
    }
  }
  return QObject::eventFilter(watched, event);
}

void AppController::setKeybindings(config::Keybindings bindings) {
  keybindings_ = std::move(bindings);
  clearPendingChords();
}

void AppController::setTheme(const theme::Theme& theme) {
  auto color_of = [](const vtcore::Rgb& c, int alpha = 255) {
    return QColor(c.r, c.g, c.b, alpha);
  };
  // Blend `over` into `base` by `t` (0..1): surfaces derived from bg/fg adapt
  // to both dark and light themes (fg is light on dark themes, dark on light).
  auto blend = [](const vtcore::Rgb& base, const vtcore::Rgb& over, double t) {
    auto mix = [t](std::uint8_t b, std::uint8_t o) {
      return static_cast<std::uint8_t>(b + (static_cast<int>(o) - static_cast<int>(b)) * t);
    };
    return QColor(mix(base.r, over.r), mix(base.g, over.g), mix(base.b, over.b));
  };
  theme_foreground_ = color_of(theme.fg);
  theme_background_ = color_of(theme.bg);
  theme_cursor_ = color_of(theme.cursor);
  theme_selection_ = color_of(theme.selection_bg, 0xb0);
  theme_ui_bg_ = color_of(theme.ui_bg);
  theme_ui_fg_ = color_of(theme.ui_fg);
  theme_ui_muted_ = color_of(theme.ui_muted);
  theme_ui_border_ = color_of(theme.ui_border);
  theme_ui_accent_ = color_of(theme.ui_accent);
  theme_ui_error_ = color_of(theme.ui_error);
  theme_ui_warning_ = color_of(theme.ui_warning);
  theme_ui_success_ = color_of(theme.ui_success);
  theme_chrome_bg_ = blend(theme.bg, theme.fg, 0.075);
  theme_surface_ = blend(theme.bg, theme.fg, 0.14);
  theme_surface_hover_ = blend(theme.bg, theme.fg, 0.21);
  theme_surface_active_ = blend(theme.bg, theme.ui_accent, 0.28);
  theme_accent_tint_ = blend(theme.bg, theme.ui_accent, 0.22);
  QVariantList pal;
  pal.reserve(16);
  for (std::size_t i = 0; i < 16; ++i) pal.push_back(color_of(theme.palette[i]));
  theme_palette_ = pal;
  emit themeChanged();
}

void AppController::setTerminalSettings(int scrollback_lines, const QString& cursor_shape,
                                        bool cursor_blink, bool copy_on_select, bool visual_bell) {
  const int lines = std::max(0, scrollback_lines);
  const QString shape =
      (cursor_shape == QStringLiteral("underline") || cursor_shape == QStringLiteral("bar"))
          ? cursor_shape
          : QStringLiteral("block");
  const bool changed = terminal_scrollback_lines_ != lines || terminal_cursor_shape_ != shape ||
                       terminal_cursor_blink_ != cursor_blink ||
                       terminal_copy_on_select_ != copy_on_select ||
                       terminal_visual_bell_ != visual_bell;
  terminal_scrollback_lines_ = lines;
  terminal_cursor_shape_ = shape;
  terminal_cursor_blink_ = cursor_blink;
  terminal_copy_on_select_ = copy_on_select;
  terminal_visual_bell_ = visual_bell;
  for (session::Workspace* ws : workspaces()) {
    session::TerminalSettings settings;
    settings.scrollback_lines = lines;
    settings.cursor_shape = shape == QStringLiteral("underline")
                                ? vtcore::CursorShape::Underline
                                : (shape == QStringLiteral("bar") ? vtcore::CursorShape::Bar
                                                                  : vtcore::CursorShape::Block);
    settings.cursor_blink = cursor_blink;
    ws->applyTerminalSettings(settings);
  }
  if (changed) emit terminalSettingsChanged();
}

void AppController::setTerminalAppearance(const QString& family, qreal size, qreal line_height,
                                          bool ligatures, qreal padding) {
  const QString new_family = family.isEmpty() ? QStringLiteral("monospace") : family;
  const qreal new_size = size > 0.0 ? size : 14.0;
  const qreal new_line_height = std::clamp<qreal>(line_height, 0.5, 3.0);
  const qreal new_padding = std::max<qreal>(0.0, padding);
  const bool changed = terminal_font_family_ != new_family ||
                       !qFuzzyCompare(terminal_font_size_ + 1.0, new_size + 1.0) ||
                       !qFuzzyCompare(terminal_line_height_ + 1.0, new_line_height + 1.0) ||
                       terminal_ligatures_ != ligatures ||
                       !qFuzzyCompare(terminal_padding_ + 1.0, new_padding + 1.0);
  terminal_font_family_ = new_family;
  terminal_font_size_ = new_size;
  terminal_line_height_ = new_line_height;
  terminal_ligatures_ = ligatures;
  terminal_padding_ = new_padding;
  if (changed) emit appearanceChanged();
}

void AppController::setWindowAppearance(qreal opacity, bool blur) {
  const qreal o = std::clamp<qreal>(opacity, 0.1, 1.0);
  if (qFuzzyCompare(window_opacity_ + 1.0, o + 1.0) && window_blur_ == blur) return;
  window_opacity_ = o;
  window_blur_ = blur;
  applyWindowEffectsToAll();
  emit appearanceChanged();
}

bool AppController::windowOpacityNative() const {
  // The xcb plugin implements QWindow::setOpacity (compositor-backed
  // _NET_WM_WINDOW_OPACITY); the Wayland plugin does not support it.
  return QGuiApplication::platformName().startsWith(QStringLiteral("xcb"));
}

void AppController::setBackgroundOpacity(qreal opacity) {
  const qreal o = std::clamp<qreal>(opacity, 0.1, 1.0);
  if (qFuzzyCompare(background_opacity_ + 1.0, o + 1.0)) return;
  background_opacity_ = o;
  emit appearanceChanged();
}

void AppController::setUiScale(qreal scale) {
  const qreal s = std::clamp<qreal>(scale, 0.5, 3.0);
  if (qFuzzyCompare(ui_scale_, s)) return;
  ui_scale_ = s;
  emit appearanceChanged();
}

void AppController::zoomFont(int step) {
  const qreal before = terminalFontSize();
  // Same limits as appearance.font_size. The offset is taken from the clamped
  // size so that stepping back from a limit responds on the first press.
  font_zoom_ = step == 0 ? 0.0 : std::clamp<qreal>(before + step, 6.0, 72.0) - terminal_font_size_;
  if (!qFuzzyCompare(before, terminalFontSize())) emit appearanceChanged();
}

void AppController::setWindowStatePath(const QString& path) {
  window_state_path_ = path;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return;
  const QJsonObject state = QJsonDocument::fromJson(file.readAll()).object();
  const QSize size(state.value(QLatin1String("width")).toInt(),
                   state.value(QLatin1String("height")).toInt());
  // Ignore missing or nonsensical values and keep the built-in default.
  if (size.width() >= 200 && size.height() >= 150 && size.width() <= 16384 &&
      size.height() <= 16384) {
    window_size_ = size;
  }
  window_maximized_ = state.value(QLatin1String("maximized")).toBool();
}

void AppController::saveWindowState() const {
  if (window_state_path_.isEmpty()) return;
  QDir().mkpath(QFileInfo(window_state_path_).absolutePath());
  QSaveFile file(window_state_path_);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
  const QJsonObject state{{QStringLiteral("width"), window_size_.width()},
                          {QStringLiteral("height"), window_size_.height()},
                          {QStringLiteral("maximized"), window_maximized_}};
  file.write(QJsonDocument(state).toJson());
  if (!file.commit()) qWarning("Prism: could not save the window size");
}

void AppController::trackWindowGeometry(const QWindow* window) {
  const Qt::WindowStates states = window->windowStates();
  if (states.testFlag(Qt::WindowMinimized) || states.testFlag(Qt::WindowFullScreen)) return;
  window_maximized_ = states.testFlag(Qt::WindowMaximized);
  // Keep the last un-maximized size so restoring the window returns to it.
  if (!window_maximized_) window_size_ = window->size();
}

QString AppController::decorationMode() const {
  return decorationModeName(
      windowDecorationMode(windows_.empty() ? nullptr : windows_.front().raw));
}

void AppController::applyWindowEffectsToAll() {
  const bool prefer_csd = QGuiApplication::platformName().startsWith(QStringLiteral("wayland"));
  for (const WindowEntry& entry : windows_) {
    if (entry.raw == nullptr) continue;
    if (WindowEffects* fx = WindowEffects::ensure(entry.raw)) {
      fx->apply(window_opacity_, window_blur_, window_corner_radius_, prefer_csd);
    }
  }
}

void AppController::clearPendingChords() {
  pending_chords_.clear();
  if (chord_timer_ != nullptr) chord_timer_->stop();
}

void AppController::setSettingsController(SettingsController* settings) {
  settings_controller_ = settings;
}

void AppController::openSettings() { setSettingsOpen(true); }
void AppController::closeSettings() { setSettingsOpen(false); }
void AppController::toggleSettings() { setSettingsOpen(!settings_open_ || !overlayIsCurrent()); }

void AppController::setCurrentWorkspace(session::Workspace* ws) {
  if (ws == nullptr || ws == currentWorkspace()) return;
  clearPendingChords();
  current_ = ws;
  emit currentWorkspaceChanged();
}

void AppController::claimOverlay() {
  if (overlayIsCurrent()) return;
  setPaletteOpen(false);
  setSearchOpen(false);
  setSettingsOpen(false);
  setSerialDialogOpen(false);
  setSshDialogOpen(false);
  rejectPendingPaste();
  overlay_workspace_ = currentWorkspace();
  emit overlayWorkspaceChanged();
}

void AppController::setSettingsOpen(bool open) {
  if (open) claimOverlay();
  if (settings_open_ == open) return;
  settings_open_ = open;
  if (open) {
    // One overlay at a time: settings replace palette/search.
    setPaletteOpen(false);
    setSearchOpen(false);
    setSerialDialogOpen(false);
    setSshDialogOpen(false);
  }
  if (!settings_open_) clearPendingChords();
  emit settingsOpenChanged();
}

bool AppController::handleKeyEvent(QKeyEvent* event) {
  if (event == nullptr || event->type() != QEvent::KeyPress) return false;
  if (settings_open_ && overlayIsCurrent() && event->key() == Qt::Key_Escape &&
      event->modifiers() == Qt::NoModifier) {
    setSettingsOpen(false);
    return true;
  }
  if (serial_dialog_open_ && overlayIsCurrent() && event->key() == Qt::Key_Escape &&
      event->modifiers() == Qt::NoModifier) {
    setSerialDialogOpen(false);
    return true;
  }
  if (ssh_dialog_open_ && overlayIsCurrent() && event->key() == Qt::Key_Escape &&
      event->modifiers() == Qt::NoModifier) {
    setSshDialogOpen(false);
    return true;
  }
  if (event->isAutoRepeat() && !pending_chords_.empty()) return true;
  const auto chord_opt = chord_from_event(event);
  if (!chord_opt) return false;
  const config::KeyChord chord = *chord_opt;

  if (!pending_chords_.empty()) {
    auto seq = pending_chords_;
    seq.push_back(chord);
    const config::ResolveResult r = keybindings_.resolve(seq);
    if (r.status == config::ResolveResult::Status::Matched) {
      clearPendingChords();
      executeCommand(QString::fromStdString(r.command));
      return true;
    }
    if (r.status == config::ResolveResult::Status::Prefix) {
      pending_chords_.push_back(chord);
      chord_timer_->start(chord_timeout_ms_);
      return true;
    }
    // Sequence failed: cancel pending and try the new chord as a fresh start.
    clearPendingChords();
  }

  const config::ResolveResult single = keybindings_.resolve({chord});
  if (single.status == config::ResolveResult::Status::Matched) {
    executeCommand(QString::fromStdString(single.command));
    return true;
  }
  if (single.status == config::ResolveResult::Status::Prefix) {
    pending_chords_ = {chord};
    chord_timer_->start(chord_timeout_ms_);
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Command palette
// ---------------------------------------------------------------------------

QString AppController::commandShortcut(const QString& id) const {
  QStringList labels;
  const std::string command = id.toStdString();
  for (const auto& b : keybindings_.bindings()) {
    if (b.command == command) {
      labels << QString::fromStdString(b.sequence.to_string());
    }
  }
  return labels.join(QStringLiteral(", "));
}

QVariantList AppController::filterCommands(const QString& query) const {
  const std::vector<config::CommandInfo> commands = config::Keybindings::builtin_commands();
  std::vector<std::string> candidates;
  candidates.reserve(commands.size());
  for (const auto& c : commands) {
    candidates.push_back(c.title + " " + c.id + " " + c.category);
  }
  const QByteArray utf8 = query.toUtf8();
  const auto matches = config::fuzzy_filter(
      std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())), candidates);
  QVariantList out;
  out.reserve(static_cast<qsizetype>(matches.size()));
  for (const auto& m : matches) {
    const auto& c = commands[static_cast<std::size_t>(m.index)];
    QVariantMap item;
    item["id"] = QString::fromStdString(c.id);
    item["title"] = QString::fromStdString(c.title);
    item["category"] = QString::fromStdString(c.category);
    item["score"] = m.score;
    item["shortcut"] = commandShortcut(item["id"].toString());
    out.push_back(item);
  }
  return out;
}

void AppController::openPalette() { setPaletteOpen(true); }
void AppController::closePalette() { setPaletteOpen(false); }
void AppController::togglePalette() { setPaletteOpen(!palette_open_ || !overlayIsCurrent()); }

void AppController::setPaletteOpen(bool open) {
  if (open) claimOverlay();
  if (palette_open_ == open) return;
  palette_open_ = open;
  if (open) {
    setSearchOpen(false);
    setSettingsOpen(false);
    setSerialDialogOpen(false);
    setSshDialogOpen(false);
  }
  emit paletteOpenChanged();
}

void AppController::openSearch() { setSearchOpen(true); }
void AppController::closeSearch() { setSearchOpen(false); }

void AppController::setSearchOpen(bool open) {
  if (open) claimOverlay();
  if (search_open_ == open) return;
  search_open_ = open;
  if (open) {
    setPaletteOpen(false);
    setSettingsOpen(false);
    setSerialDialogOpen(false);
    setSshDialogOpen(false);
  }
  emit searchOpenChanged();
}

// ---------------------------------------------------------------------------
// Serial connections
// ---------------------------------------------------------------------------

void AppController::setSerialDialogOpen(bool open) {
  if (open) claimOverlay();
  if (serial_dialog_open_ == open) return;
  serial_dialog_open_ = open;
  if (open) {
    setPaletteOpen(false);
    setSearchOpen(false);
    setSettingsOpen(false);
    setSshDialogOpen(false);
    clearPendingChords();
  }
  emit serialDialogOpenChanged();
}

QVariantList AppController::serialPorts() const {
  QVariantList out;
  for (const pty::SerialPortInfo& port : pty::list_serial_ports()) {
    out.push_back(
        QVariantMap{{QStringLiteral("device"), QString::fromStdString(port.device)},
                    {QStringLiteral("description"), QString::fromStdString(port.description)}});
  }
  return out;
}

QVariantMap AppController::serialDefaults() const {
  const pty::SerialConfig d;
  QVariantMap out{{QStringLiteral("device"), QString()},
                  {QStringLiteral("baud"), d.baud},
                  {QStringLiteral("dataBits"), d.data_bits},
                  {QStringLiteral("parity"), QStringLiteral("none")},
                  {QStringLiteral("stopBits"), d.stop_bits},
                  {QStringLiteral("flow"), QStringLiteral("none")},
                  {QStringLiteral("enter"), QStringLiteral("cr")},
                  {QStringLiteral("backspaceCtrlH"), d.backspace_sends_ctrl_h},
                  {QStringLiteral("localEcho"), d.local_echo},
                  {QStringLiteral("implicitCr"), d.implicit_cr},
                  {QStringLiteral("autoReconnect"), d.auto_reconnect},
                  {QStringLiteral("remembered"), !serial_last_.isEmpty()}};
  for (auto it = serial_last_.cbegin(); it != serial_last_.cend(); ++it) {
    if (out.contains(it.key())) out[it.key()] = it.value();
  }
  return out;
}

QString AppController::connectSerial(const QVariantMap& settings) {
  if (workspace_ == nullptr) return QStringLiteral("No workspace");
  pty::SerialConfig c;
  auto text = [&](const char* key) { return settings.value(QLatin1String(key)).toString(); };
  auto flag = [&](const char* key, bool fallback) {
    return settings.value(QLatin1String(key), fallback).toBool();
  };
  c.device = text("device").toStdString();
  c.baud = settings.value(QStringLiteral("baud"), c.baud).toInt();
  c.data_bits = settings.value(QStringLiteral("dataBits"), c.data_bits).toInt();
  c.stop_bits = settings.value(QStringLiteral("stopBits"), c.stop_bits).toInt();
  if (text("parity") == QLatin1String("even")) c.parity = pty::SerialConfig::Parity::Even;
  if (text("parity") == QLatin1String("odd")) c.parity = pty::SerialConfig::Parity::Odd;
  if (text("flow") == QLatin1String("hardware")) c.flow = pty::SerialConfig::Flow::Hardware;
  if (text("flow") == QLatin1String("software")) c.flow = pty::SerialConfig::Flow::Software;
  if (text("enter") == QLatin1String("lf")) c.enter = pty::SerialConfig::Enter::Lf;
  if (text("enter") == QLatin1String("crlf")) c.enter = pty::SerialConfig::Enter::CrLf;
  c.backspace_sends_ctrl_h = flag("backspaceCtrlH", c.backspace_sends_ctrl_h);
  c.local_echo = flag("localEcho", c.local_echo);
  c.implicit_cr = flag("implicitCr", c.implicit_cr);
  c.auto_reconnect = flag("autoReconnect", c.auto_reconnect);

  auto port = std::make_shared<pty::SerialPort>();
  std::string error;
  if (!port->open(c, &error)) return QString::fromStdString(error);
  currentWorkspace()->newSerialTab(std::move(port));

  serial_last_ = settings;
  if (!serial_state_path_.isEmpty()) {
    QDir().mkpath(QFileInfo(serial_state_path_).absolutePath());
    QSaveFile file(serial_state_path_);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
      file.write(QJsonDocument(QJsonObject::fromVariantMap(serial_last_)).toJson());
      if (!file.commit()) qWarning("Prism: could not save the serial settings");
    }
  }
  setSerialDialogOpen(false);
  return {};
}

void AppController::setSerialStatePath(const QString& path) {
  serial_state_path_ = path;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return;
  serial_last_ = QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
}

// ---------------------------------------------------------------------------
// SSH connections
//
// Connection details are private: nothing here is logged, and nothing is
// written except by an explicit save.
// ---------------------------------------------------------------------------

namespace {

session::SshProfile ssh_profile_from(const QVariantMap& map) {
  auto text = [&](const char* key) { return map.value(QLatin1String(key)).toString().trimmed(); };
  session::SshProfile p;
  p.name = text("name");
  p.host = text("host");
  p.user = text("user");
  const QString port = text("port");
  if (!port.isEmpty() && port != QLatin1String("0")) {
    bool ok = false;
    p.port = port.toInt(&ok);
    if (!ok || p.port == 0) p.port = -1;  // rejected by ssh_validate()
  }
  p.identity = text("identity");
  p.jump = text("jump").remove(u' ');
  p.forward_agent = map.value(QStringLiteral("forwardAgent")).toBool();
  p.remote_clipboard = map.value(QStringLiteral("remoteClipboard")).toBool();
  p.from_config = map.value(QStringLiteral("fromConfig")).toBool();
  return p;
}

QVariantMap ssh_profile_map(const session::SshProfile& p) {
  return {{QStringLiteral("name"), p.name},
          {QStringLiteral("host"), p.host},
          {QStringLiteral("user"), p.user},
          {QStringLiteral("port"), p.port},
          {QStringLiteral("identity"), p.identity},
          {QStringLiteral("jump"), p.jump},
          {QStringLiteral("forwardAgent"), p.forward_agent},
          {QStringLiteral("remoteClipboard"), p.remote_clipboard},
          {QStringLiteral("fromConfig"), p.from_config},
          {QStringLiteral("target"), p.target()}};
}

}  // namespace

void AppController::setSshDialogOpen(bool open) {
  if (open) claimOverlay();
  if (ssh_dialog_open_ == open) return;
  ssh_dialog_open_ = open;
  if (open) {
    setPaletteOpen(false);
    setSearchOpen(false);
    setSettingsOpen(false);
    setSerialDialogOpen(false);
    clearPendingChords();
  }
  emit sshDialogOpenChanged();
}

QVariantList AppController::sshConnections() const {
  QVariantList out;
  if (const auto saved = session::load_ssh_profiles(ssh_state_path_)) {
    for (const session::SshProfile& p : *saved) out.push_back(ssh_profile_map(p));
  }
  if (!ssh_config_dir_.isEmpty()) {
    for (const QString& alias : session::ssh_config_hosts(ssh_config_dir_)) {
      session::SshProfile p;
      p.name = p.host = alias;
      p.from_config = true;
      out.push_back(ssh_profile_map(p));
    }
  }
  return out;
}

QString AppController::sshStoreError() const {
  QString error;
  (void)session::load_ssh_profiles(ssh_state_path_, &error);
  return error;
}

QString AppController::saveSshConnection(const QVariantMap& connection,
                                         const QString& previousName) {
  session::SshProfile p = ssh_profile_from(connection);
  p.from_config = false;
  if (p.name.isEmpty()) p.name = p.host.left(64);
  if (const QString error = session::ssh_validate(p); !error.isEmpty()) return error;
  if (ssh_state_path_.isEmpty()) return QStringLiteral("Saving connections is not available");
  QString error;
  auto saved = session::load_ssh_profiles(ssh_state_path_, &error);
  if (!saved) return error;
  auto named = [&](const QString& name) {
    return std::find_if(saved->begin(), saved->end(),
                        [&](const session::SshProfile& s) { return s.name == name; });
  };
  if (p.name != previousName && named(p.name) != saved->end()) {
    return QStringLiteral("Another connection already has this name.");
  }
  if (const auto it = named(previousName); it != saved->end()) {
    *it = p;
  } else {
    saved->push_back(p);
  }
  if (!session::save_ssh_profiles(ssh_state_path_, *saved, &error)) return error;
  return {};
}

QString AppController::deleteSshConnection(const QString& name) {
  QString error;
  auto saved = session::load_ssh_profiles(ssh_state_path_, &error);
  if (!saved) return error;
  std::erase_if(*saved, [&](const session::SshProfile& s) { return s.name == name; });
  if (!session::save_ssh_profiles(ssh_state_path_, *saved, &error)) return error;
  return {};
}

QString AppController::connectSsh(const QVariantMap& connection) {
  if (workspace_ == nullptr) return QStringLiteral("No workspace");
  const session::SshProfile p = ssh_profile_from(connection);
  if (const QString error = session::ssh_validate(p); !error.isEmpty()) return error;
  if (!p.from_config && !p.identity.isEmpty()) {
    const QString path = p.identity.startsWith(QLatin1String("~/"))
                             ? QDir::homePath() + p.identity.mid(1)
                             : p.identity;
    if (!QFileInfo(path).isFile()) return QStringLiteral("The key file does not exist.");
  }
  const QString ssh = session::find_ssh();
  if (ssh.isEmpty()) return QStringLiteral("The ssh client is not installed (OpenSSH).");
  currentWorkspace()->newSshTab(p, ssh);
  setSshDialogOpen(false);
  return {};
}

// ---------------------------------------------------------------------------
// Clipboard / paste
// ---------------------------------------------------------------------------

void AppController::setConfirmMultilinePaste(bool enabled) {
  if (confirm_multiline_paste_ == enabled) return;
  confirm_multiline_paste_ = enabled;
  emit confirmMultilinePasteChanged();
}

void AppController::pasteFromClipboard() {
  if (QGuiApplication::clipboard() == nullptr) return;
  pasteText(QGuiApplication::clipboard()->text(QClipboard::Clipboard));
}

void AppController::pasteText(const QString& text) {
  if (text.isEmpty() || workspace_ == nullptr) return;
  if (confirm_multiline_paste_ && text.contains(QLatin1Char('\n'))) {
    claimOverlay();
    paste_target_ = currentWorkspace()->activeSession();
    pending_paste_ = text;
    if (!has_pending_paste_) {
      has_pending_paste_ = true;
      emit pendingPasteChanged();
    }
    emit multiLinePasteRequested(text);
    return;
  }
  if (session::Session* s = currentWorkspace()->activeSession(); s != nullptr) {
    s->pasteFromText(text);
  }
}

void AppController::acceptPendingPaste() {
  if (!has_pending_paste_) return;
  const QString text = pending_paste_;
  pending_paste_.clear();
  has_pending_paste_ = false;
  emit pendingPasteChanged();
  if (session::Session* s = paste_target_.data(); s != nullptr) {
    s->pasteFromText(text);
  }
}

void AppController::rejectPendingPaste() {
  if (!has_pending_paste_) return;
  pending_paste_.clear();
  has_pending_paste_ = false;
  emit pendingPasteChanged();
}

// ---------------------------------------------------------------------------
// Command dispatch
// ---------------------------------------------------------------------------

void AppController::executeCommand(const QString& id) {
  if (workspace_ == nullptr) return;
  const QString cmd = id;
  session::Workspace* const ws = currentWorkspace();
  if (cmd == QLatin1String("tab.new")) {
    ws->newTab();
  } else if (cmd == QLatin1String("tab.close")) {
    ws->closeTab(ws->activeTab());
  } else if (cmd == QLatin1String("tab.next")) {
    ws->nextTab();
  } else if (cmd == QLatin1String("tab.prev")) {
    ws->prevTab();
  } else if (cmd == QLatin1String("tab.rename")) {
    // UI-level action (tab inline editor).
  } else if (cmd == QLatin1String("pane.splitRight")) {
    ws->splitFocused(true);
  } else if (cmd == QLatin1String("pane.splitDown")) {
    ws->splitFocused(false);
  } else if (cmd == QLatin1String("pane.close")) {
    const std::uint32_t sid = ws->activeSessionId();
    if (sid != 0) ws->closePane(sid);
  } else if (cmd == QLatin1String("pane.zoom")) {
    const std::uint32_t sid = ws->activeSessionId();
    if (sid != 0) ws->zoomPane(sid);
  } else if (cmd == QLatin1String("pane.focusLeft")) {
    ws->focusDirection(0);
  } else if (cmd == QLatin1String("pane.focusRight")) {
    ws->focusDirection(1);
  } else if (cmd == QLatin1String("pane.focusUp")) {
    ws->focusDirection(2);
  } else if (cmd == QLatin1String("pane.focusDown")) {
    ws->focusDirection(3);
  } else if (cmd == QLatin1String("pane.next")) {
    ws->focusNextPane();
  } else if (cmd == QLatin1String("window.new")) {
    (void)openWindow();
  } else if (cmd == QLatin1String("window.close")) {
    emit windowCloseRequested();
  } else if (cmd == QLatin1String("clipboard.copy")) {
    if (session::Session* s = ws->activeSession(); s != nullptr) s->copySelection();
  } else if (cmd == QLatin1String("clipboard.paste")) {
    if ((serial_dialog_open_ || ssh_dialog_open_) && overlayIsCurrent()) return;
    pasteFromClipboard();
  } else if (cmd == QLatin1String("clipboard.copyLastOutput")) {
    if (session::Session* s = ws->activeSession(); s != nullptr) s->copyLastOutput();
  } else if (cmd == QLatin1String("scroll.pageUp")) {
    if (session::Session* s = ws->activeSession(); s != nullptr) {
      const int rows = s->snapshot() ? std::max(1, s->snapshot()->rows) : 24;
      s->scrollBy(rows);
    }
  } else if (cmd == QLatin1String("scroll.pageDown")) {
    if (session::Session* s = ws->activeSession(); s != nullptr) {
      const int rows = s->snapshot() ? std::max(1, s->snapshot()->rows) : 24;
      s->scrollBy(-rows);
    }
  } else if (cmd == QLatin1String("prompt.previous")) {
    if (session::Session* s = ws->activeSession(); s != nullptr) s->jumpToPrompt(-1);
  } else if (cmd == QLatin1String("prompt.next")) {
    if (session::Session* s = ws->activeSession(); s != nullptr) s->jumpToPrompt(1);
  } else if (cmd == QLatin1String("view.zoomIn")) {
    zoomFont(1);
  } else if (cmd == QLatin1String("view.zoomOut")) {
    zoomFont(-1);
  } else if (cmd == QLatin1String("view.zoomReset")) {
    zoomFont(0);
  } else if (cmd == QLatin1String("ssh.open")) {
    openSshDialog();
  } else if (cmd == QLatin1String("serial.new")) {
    openSerialDialog();
  } else if (cmd == QLatin1String("connection.toggle")) {
    if (session::Session* s = ws->activeSession(); s != nullptr) s->toggleConnection();
  } else if (cmd == QLatin1String("serial.sendBreak")) {
    if (session::Session* s = ws->activeSession(); s != nullptr) s->sendBreak();
  } else if (cmd == QLatin1String("search.open")) {
    openSearch();
  } else if (cmd == QLatin1String("search.next")) {
    if (session::Session* s = ws->activeSession(); s != nullptr) s->searchNext();
  } else if (cmd == QLatin1String("search.prev")) {
    if (session::Session* s = ws->activeSession(); s != nullptr) s->searchPrevious();
  } else if (cmd == QLatin1String("commandPalette.open")) {
    togglePalette();
  } else if (cmd == QLatin1String("settings.open")) {
    toggleSettings();
    emit settingsRequested();
  } else if (cmd == QLatin1String("app.quit")) {
    emit quitRequested();
  }
  emit commandExecuted(cmd);
}

// ---------------------------------------------------------------------------
// Windows
// ---------------------------------------------------------------------------

QQuickView* AppController::createWindowForWorkspace(session::Workspace* ws, bool show) {
  if (ws == nullptr) return nullptr;
  auto* view = new QQuickView();
  // Alpha-capable surface + transparent clear color so the terminal
  // background can be translucent (appearance.background_opacity) with the
  // desktop showing through; opaque content simply paints over it.
  QSurfaceFormat format = view->format();
  format.setAlphaBufferSize(8);
  view->setFormat(format);
  view->setColor(QColor(0, 0, 0, 0));
  view->rootContext()->setContextProperty(QStringLiteral("app"), this);
  view->rootContext()->setContextProperty(QStringLiteral("workspace"), ws);
  view->setResizeMode(QQuickView::SizeRootObjectToView);
  view->setSource(QUrl(QStringLiteral("qrc:/Shell.qml")));
  if (view->status() != QQuickView::Ready) {
    for (const auto& err : view->errors()) {
      qWarning("Prism: QML error: %s", qPrintable(err.toString()));
    }
    delete view;
    return nullptr;
  }
  view->resize(window_size_);
  if (window_maximized_) view->setWindowStates(Qt::WindowMaximized);
  // No QWindow::setOpacity here: WindowEffects::apply (below) handles the
  // native path on X11, and QML applies opacity on Wayland where the
  // platform plugin would only warn. Calling it unconditionally printed
  // "This plugin does not support setting window opacity" on Wayland.
  if (WindowEffects* fx = WindowEffects::ensure(view)) {
    fx->apply(window_opacity_, window_blur_, window_corner_radius_,
              QGuiApplication::platformName().startsWith(QStringLiteral("wayland")));
  }
  view->setTitle(ws->activeTitle());
  connect(ws, &session::Workspace::layoutChanged, view, [view, ws]() {
    if (view != nullptr) view->setTitle(ws->activeTitle());
  });
  view->installEventFilter(this);

  WindowEntry entry;
  entry.view = view;
  entry.workspace = ws;
  entry.raw = view;
  windows_.push_back(entry);

  connect(view, &QObject::destroyed, this, [this, raw = view]() {
    for (auto it = windows_.begin(); it != windows_.end(); ++it) {
      if (it->raw != raw) continue;
      session::Workspace* owned = it->workspace.data();
      const bool owns_workspace =
          owned != nullptr && owned != workspace_ && owned->parent() == this;
      windows_.erase(it);
      // Hand over to a window that is left, dropping this one's overlays.
      if (!windows_.empty() && owned == currentWorkspace()) {
        setCurrentWorkspace(windows_.back().workspace.data());
      }
      if (!windows_.empty() && owned == overlayWorkspace()) claimOverlay();
      if (owns_workspace) delete owned;
      break;
    }
    emit windowCountChanged();
    if (windows_.empty()) emit quitRequested();
  });

  emit windowCreated(view);
  emit windowCountChanged();
  if (show) view->show();
  return view;
}

std::vector<session::Workspace*> AppController::workspaces() const {
  std::vector<session::Workspace*> out;
  if (workspace_ != nullptr) out.push_back(workspace_);
  for (const auto& entry : windows_) {
    if (entry.workspace != nullptr && entry.workspace != workspace_) {
      out.push_back(entry.workspace.data());
    }
  }
  return out;
}

session::Workspace* AppController::newWindowWorkspace() {
  auto* ws = new session::Workspace(this);
  ws->setDefaultProfile(workspace_->defaultProfile());
  ws->setShellIntegration(workspace_->shellIntegration());
  ws->setTerminalSettings(workspace_->terminalSettings());
  return ws;
}

QWindow* AppController::openWindow() {
  if (workspace_ == nullptr) return nullptr;
  auto* ws = newWindowWorkspace();
  ws->newTab();
  QQuickView* view = createWindowForWorkspace(ws, false);
  if (view == nullptr) {
    delete ws;
    return nullptr;
  }
  view->show();
  return view;
}

void AppController::detachTabToNewWindow(int tabIndex) {
  if (workspace_ == nullptr) return;
  auto handle = currentWorkspace()->takeTab(tabIndex);
  if (!handle) return;
  auto* ws = newWindowWorkspace();
  if (!ws->adoptTab(std::move(*handle))) {
    delete ws;
    return;
  }
  QQuickView* view = createWindowForWorkspace(ws, false);
  if (view == nullptr) {
    delete ws;
    return;
  }
  view->show();
}

int AppController::windowCount() const {
  int count = 0;
  for (const auto& entry : windows_) {
    if (entry.view) ++count;
  }
  return count;
}

QList<QQuickView*> AppController::windows() const {
  QList<QQuickView*> out;
  for (const auto& entry : windows_) {
    if (entry.view) out.append(entry.view.data());
  }
  return out;
}

}  // namespace prism::app

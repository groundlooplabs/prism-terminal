// SPDX-License-Identifier: MIT
// Prism app — global shortcuts, command dispatch, command palette state and
// multi-window management (PLAN.md T3.3, T3.5).
#pragma once

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QWindow>

#include <algorithm>
#include <optional>
#include <vector>

#include "prism/app/settings_controller.hpp"
#include "prism/config/keybindings.hpp"
#include "prism/session/workspace.hpp"
#include "prism/theme/theme.hpp"

class QKeyEvent;
class QQuickView;
class QTimer;

namespace prism::app {

class AppController : public QObject {
  Q_OBJECT
  Q_PROPERTY(prism::session::Workspace* workspace READ workspace CONSTANT)
  Q_PROPERTY(bool paletteOpen READ paletteOpen WRITE setPaletteOpen NOTIFY paletteOpenChanged)
  Q_PROPERTY(bool searchOpen READ searchOpen WRITE setSearchOpen NOTIFY searchOpenChanged)
  Q_PROPERTY(bool confirmMultilinePaste READ confirmMultilinePaste WRITE setConfirmMultilinePaste
                 NOTIFY confirmMultilinePasteChanged)
  Q_PROPERTY(bool hasPendingPaste READ hasPendingPaste NOTIFY pendingPasteChanged)
  Q_PROPERTY(QString pendingPasteText READ pendingPasteText NOTIFY pendingPasteChanged)
  Q_PROPERTY(QColor themeForeground READ themeForeground NOTIFY themeChanged)
  Q_PROPERTY(QColor themeBackground READ themeBackground NOTIFY themeChanged)
  Q_PROPERTY(QColor themeCursor READ themeCursor NOTIFY themeChanged)
  Q_PROPERTY(QColor themeSelection READ themeSelection NOTIFY themeChanged)
  Q_PROPERTY(QVariantList themePalette READ themePalette NOTIFY themeChanged)
  // Theme UI tokens ([ui] in theme TOML) + surfaces derived from bg/fg/accent
  // so QML chrome follows the active theme instead of hardcoded greys.
  Q_PROPERTY(QColor themeUiBg READ themeUiBg NOTIFY themeChanged)
  Q_PROPERTY(QColor themeUiFg READ themeUiFg NOTIFY themeChanged)
  Q_PROPERTY(QColor themeUiMuted READ themeUiMuted NOTIFY themeChanged)
  Q_PROPERTY(QColor themeUiBorder READ themeUiBorder NOTIFY themeChanged)
  Q_PROPERTY(QColor themeUiAccent READ themeUiAccent NOTIFY themeChanged)
  Q_PROPERTY(QColor themeUiError READ themeUiError NOTIFY themeChanged)
  Q_PROPERTY(QColor themeUiWarning READ themeUiWarning NOTIFY themeChanged)
  Q_PROPERTY(QColor themeUiSuccess READ themeUiSuccess NOTIFY themeChanged)
  Q_PROPERTY(QColor themeChromeBg READ themeChromeBg NOTIFY themeChanged)
  Q_PROPERTY(QColor themeSurface READ themeSurface NOTIFY themeChanged)
  Q_PROPERTY(QColor themeSurfaceHover READ themeSurfaceHover NOTIFY themeChanged)
  Q_PROPERTY(QColor themeSurfaceActive READ themeSurfaceActive NOTIFY themeChanged)
  Q_PROPERTY(QColor themeAccentTint READ themeAccentTint NOTIFY themeChanged)
  Q_PROPERTY(QString terminalFontFamily READ terminalFontFamily NOTIFY appearanceChanged)
  Q_PROPERTY(qreal terminalFontSize READ terminalFontSize NOTIFY appearanceChanged)
  Q_PROPERTY(qreal terminalLineHeight READ terminalLineHeight NOTIFY appearanceChanged)
  Q_PROPERTY(bool terminalLigatures READ terminalLigatures NOTIFY appearanceChanged)
  Q_PROPERTY(qreal terminalPadding READ terminalPadding NOTIFY appearanceChanged)
  Q_PROPERTY(
      int terminalScrollbackLines READ terminalScrollbackLines NOTIFY terminalSettingsChanged)
  Q_PROPERTY(QString terminalCursorShape READ terminalCursorShape NOTIFY terminalSettingsChanged)
  Q_PROPERTY(bool terminalCursorBlink READ terminalCursorBlink NOTIFY terminalSettingsChanged)
  Q_PROPERTY(bool terminalCopyOnSelect READ terminalCopyOnSelect NOTIFY terminalSettingsChanged)
  Q_PROPERTY(bool terminalVisualBell READ terminalVisualBell NOTIFY terminalSettingsChanged)
  Q_PROPERTY(qreal windowOpacity READ windowOpacity NOTIFY appearanceChanged)
  Q_PROPERTY(qreal uiScale READ uiScale NOTIFY appearanceChanged)
  Q_PROPERTY(qreal backgroundOpacity READ backgroundOpacity NOTIFY appearanceChanged)
  /// True when the platform plugin applies window opacity natively (X11):
  /// QML must then not apply it again (would square the factor).
  Q_PROPERTY(bool windowOpacityNative READ windowOpacityNative CONSTANT)
  Q_PROPERTY(bool windowBlur READ windowBlur NOTIFY appearanceChanged)
  Q_PROPERTY(int windowCornerRadius READ windowCornerRadius NOTIFY appearanceChanged)
  Q_PROPERTY(QString decorationMode READ decorationMode NOTIFY appearanceChanged)
  Q_PROPERTY(prism::app::SettingsController* settings READ settings CONSTANT)
  Q_PROPERTY(bool serialDialogOpen READ serialDialogOpen NOTIFY serialDialogOpenChanged)
  /// The workspace of the window last used; commands apply to it.
  Q_PROPERTY(prism::session::Workspace* currentWorkspace READ currentWorkspace NOTIFY
                 currentWorkspaceChanged)
  /// The workspace whose window shows the open dialog or overlay.
  Q_PROPERTY(prism::session::Workspace* overlayWorkspace READ overlayWorkspace NOTIFY
                 overlayWorkspaceChanged)
  Q_PROPERTY(bool sshDialogOpen READ sshDialogOpen NOTIFY sshDialogOpenChanged)
  Q_PROPERTY(bool settingsOpen READ settingsOpen WRITE setSettingsOpen NOTIFY settingsOpenChanged)

 public:
  explicit AppController(session::Workspace* workspace, QObject* parent = nullptr);
  ~AppController() override;

  session::Workspace* workspace() const { return workspace_; }
  session::Workspace* currentWorkspace() const {
    return current_ != nullptr ? current_.data() : workspace_;
  }
  session::Workspace* overlayWorkspace() const {
    return overlay_workspace_ != nullptr ? overlay_workspace_.data() : workspace_;
  }
  /// Every window's workspace, the primary one first (even without a window).
  std::vector<session::Workspace*> workspaces() const;

  config::Keybindings& keybindings() { return keybindings_; }
  const config::Keybindings& keybindings() const { return keybindings_; }
  /// Replace the active keybindings (e.g. after config reload).
  void setKeybindings(config::Keybindings bindings);
  /// Apply a theme to QML bindings (palette + terminal colors).
  void setTheme(const theme::Theme& theme);
  /// Apply terminal font preferences from config.
  void setTerminalAppearance(const QString& family, qreal size, qreal line_height = 1.15,
                             bool ligatures = true, qreal padding = 10.0);
  /// Apply `[terminal]` settings: forwards scrollback/cursor to all sessions
  /// in the workspace and exposes copy-on-select/visual-bell to QML.
  void setTerminalSettings(int scrollback_lines, const QString& cursor_shape, bool cursor_blink,
                           bool copy_on_select, bool visual_bell);
  /// Apply window-level appearance (background opacity) to existing and new
  /// windows. Blur is a compositor hint applied in the window-effects layer.
  void setWindowAppearance(qreal opacity, bool blur = false);
  /// Terminal background alpha (0.1–1.0) applied by QML to the pane/terminal
  /// background only; text and chrome stay opaque. 1.0 = solid background.
  void setBackgroundOpacity(qreal opacity);
  void setUiScale(qreal scale);

  QColor themeForeground() const { return theme_foreground_; }
  QColor themeBackground() const { return theme_background_; }
  QColor themeCursor() const { return theme_cursor_; }
  QColor themeSelection() const { return theme_selection_; }
  QVariantList themePalette() const { return theme_palette_; }
  QColor themeUiBg() const { return theme_ui_bg_; }
  QColor themeUiFg() const { return theme_ui_fg_; }
  QColor themeUiMuted() const { return theme_ui_muted_; }
  QColor themeUiBorder() const { return theme_ui_border_; }
  QColor themeUiAccent() const { return theme_ui_accent_; }
  QColor themeUiError() const { return theme_ui_error_; }
  QColor themeUiWarning() const { return theme_ui_warning_; }
  QColor themeUiSuccess() const { return theme_ui_success_; }
  QColor themeChromeBg() const { return theme_chrome_bg_; }
  QColor themeSurface() const { return theme_surface_; }
  QColor themeSurfaceHover() const { return theme_surface_hover_; }
  QColor themeSurfaceActive() const { return theme_surface_active_; }
  QColor themeAccentTint() const { return theme_accent_tint_; }
  QString terminalFontFamily() const { return terminal_font_family_; }
  /// Configured size plus the view.zoom* offset (not saved to the config).
  qreal terminalFontSize() const {
    return std::clamp<qreal>(terminal_font_size_ + font_zoom_, 6.0, 72.0);
  }
  qreal terminalLineHeight() const { return terminal_line_height_; }
  bool terminalLigatures() const { return terminal_ligatures_; }
  qreal terminalPadding() const { return terminal_padding_; }
  int terminalScrollbackLines() const { return terminal_scrollback_lines_; }
  QString terminalCursorShape() const { return terminal_cursor_shape_; }
  bool terminalCursorBlink() const { return terminal_cursor_blink_; }
  bool terminalCopyOnSelect() const { return terminal_copy_on_select_; }
  bool terminalVisualBell() const { return terminal_visual_bell_; }
  qreal windowOpacity() const { return window_opacity_; }
  qreal backgroundOpacity() const { return background_opacity_; }
  qreal uiScale() const { return ui_scale_; }
  bool windowOpacityNative() const;
  bool windowBlur() const { return window_blur_; }
  int windowCornerRadius() const { return window_corner_radius_; }
  QString decorationMode() const;

  // ------------------------------------------------------------ window state
  /// Remember the window size and maximized state in `path` (JSON): loads it
  /// now, for windows created afterwards, and saves it when a window closes.
  void setWindowStatePath(const QString& path);
  void saveWindowState() const;

  /// Settings GUI backend (optional; null when no settings UI is attached).
  SettingsController* settings() const { return settings_controller_; }
  void setSettingsController(SettingsController* settings);
  bool settingsOpen() const { return settings_open_; }
  void setSettingsOpen(bool open);
  Q_INVOKABLE void openSettings();
  Q_INVOKABLE void closeSettings();
  Q_INVOKABLE void toggleSettings();

  // ------------------------------------------------------------ key routing
  /// Route a key press through the keybinding trie. Returns true if the event
  /// was consumed (command executed or chord prefix pending).
  bool handleKeyEvent(QKeyEvent* event);
  /// Install the controller as an event filter on `window` so its key presses
  /// are routed through handleKeyEvent() before reaching terminal views.
  void installOnWindow(QWindow* window);
  bool eventFilter(QObject* watched, QEvent* event) override;
  bool chordPending() const { return !pending_chords_.empty(); }
  void setChordTimeoutMs(int ms) { chord_timeout_ms_ = ms; }

  // ---------------------------------------------------------- command palette
  Q_INVOKABLE QVariantList filterCommands(const QString& query) const;
  Q_INVOKABLE void executeCommand(const QString& id);
  Q_INVOKABLE QString commandShortcut(const QString& id) const;
  Q_INVOKABLE void openPalette();
  Q_INVOKABLE void closePalette();
  Q_INVOKABLE void togglePalette();
  bool paletteOpen() const { return palette_open_; }
  void setPaletteOpen(bool open);

  // ---------------------------------------------------------------- search UI
  bool searchOpen() const { return search_open_; }
  void setSearchOpen(bool open);
  Q_INVOKABLE void openSearch();
  Q_INVOKABLE void closeSearch();

  // ------------------------------------------------------------------ serial
  bool serialDialogOpen() const { return serial_dialog_open_; }
  void setSerialDialogOpen(bool open);
  Q_INVOKABLE void openSerialDialog() { setSerialDialogOpen(true); }
  Q_INVOKABLE void closeSerialDialog() { setSerialDialogOpen(false); }
  /// Detected ports as {device, description} maps.
  Q_INVOKABLE QVariantList serialPorts() const;
  /// Dialog values: the last successful connection, else the defaults.
  Q_INVOKABLE QVariantMap serialDefaults() const;
  /// Open the port described by `settings` (keys as in serialDefaults()) in a
  /// new tab. Returns an empty string, or the reason it failed.
  Q_INVOKABLE QString connectSerial(const QVariantMap& settings);
  /// Remember the last successful connection in `path` (JSON).
  void setSerialStatePath(const QString& path);

  // --------------------------------------------------------------------- ssh
  bool sshDialogOpen() const { return ssh_dialog_open_; }
  void setSshDialogOpen(bool open);
  Q_INVOKABLE void openSshDialog() { setSshDialogOpen(true); }
  Q_INVOKABLE void closeSshDialog() { setSshDialogOpen(false); }
  /// Saved connections, then ~/.ssh/config aliases (fromConfig = true), as
  /// maps with the keys name, host, user, port, identity, jump, forwardAgent,
  /// remoteClipboard, fromConfig and target.
  Q_INVOKABLE QVariantList sshConnections() const;
  /// Why the saved connections cannot be loaded, or an empty string.
  Q_INVOKABLE QString sshStoreError() const;
  /// Save `connection`, replacing the entry named `previousName` if any.
  /// Returns an empty string, or the reason it failed.
  Q_INVOKABLE QString saveSshConnection(const QVariantMap& connection, const QString& previousName);
  Q_INVOKABLE QString deleteSshConnection(const QString& name);
  /// Open `connection` in a new tab without saving anything.
  Q_INVOKABLE QString connectSsh(const QVariantMap& connection);
  /// Where saved connections live, and the directory holding ssh's config.
  void setSshStatePath(const QString& path) { ssh_state_path_ = path; }
  void setSshConfigDir(const QString& dir) { ssh_config_dir_ = dir; }

  // ------------------------------------------------------- clipboard / paste
  bool confirmMultilinePaste() const { return confirm_multiline_paste_; }
  void setConfirmMultilinePaste(bool enabled);
  bool hasPendingPaste() const { return has_pending_paste_; }
  QString pendingPasteText() const { return pending_paste_; }
  Q_INVOKABLE void pasteFromClipboard();
  Q_INVOKABLE void pasteText(const QString& text);
  Q_INVOKABLE void acceptPendingPaste();
  Q_INVOKABLE void rejectPendingPaste();

  // ------------------------------------------------------------- multi-window
  /// Create a window showing `ws` (used for the initial window and by
  /// openWindow()). Installs the key filter and tracks the window.
  QQuickView* createWindowForWorkspace(session::Workspace* ws, bool show);
  /// Open a new window with a fresh workspace and one terminal tab.
  Q_INVOKABLE QWindow* openWindow();
  /// Detach tab `tabIndex` of the current workspace into a new window (T3.5).
  Q_INVOKABLE void detachTabToNewWindow(int tabIndex);
  Q_INVOKABLE int windowCount() const;
  QList<QQuickView*> windows() const;

 signals:
  void paletteOpenChanged();
  void searchOpenChanged();
  void confirmMultilinePasteChanged();
  void pendingPasteChanged();
  void commandExecuted(const QString& id);
  void quitRequested();
  void settingsRequested();
  void windowCloseRequested();
  void windowCreated(QWindow* window);
  void windowCountChanged();
  void multiLinePasteRequested(const QString& text);
  void themeChanged();
  void appearanceChanged();
  void terminalSettingsChanged();
  void settingsOpenChanged();
  void serialDialogOpenChanged();
  void sshDialogOpenChanged();
  void currentWorkspaceChanged();
  void overlayWorkspaceChanged();

 private:
  struct WindowEntry {
    QPointer<QQuickView> view;
    QPointer<session::Workspace> workspace;
    QQuickView* raw = nullptr;
  };
  void clearPendingChords();
  void setCurrentWorkspace(session::Workspace* ws);
  /// Move the overlays to the current window, closing any open in another one.
  void claimOverlay();
  bool overlayIsCurrent() const { return overlayWorkspace() == currentWorkspace(); }
  /// A workspace for a new window, configured like the primary one.
  session::Workspace* newWindowWorkspace();
  void applyWindowEffectsToAll();
  /// Step the terminal font size by `step` points; 0 restores the configured one.
  void zoomFont(int step);
  void trackWindowGeometry(const QWindow* window);

  session::Workspace* workspace_ = nullptr;
  QPointer<session::Workspace> current_;
  QPointer<session::Workspace> overlay_workspace_;
  /// Where a paste awaiting confirmation goes, whatever gets focus meanwhile.
  QPointer<session::Session> paste_target_;
  config::Keybindings keybindings_;
  QTimer* chord_timer_ = nullptr;
  int chord_timeout_ms_ = 2000;
  std::vector<config::KeyChord> pending_chords_;
  bool palette_open_ = false;
  bool search_open_ = false;
  bool confirm_multiline_paste_ = true;
  bool has_pending_paste_ = false;
  QString pending_paste_;
  QColor theme_foreground_{0xe5, 0xe5, 0xe5};
  QColor theme_background_{0x12, 0x12, 0x16};
  QColor theme_cursor_{0xff, 0xff, 0xff};
  QColor theme_selection_{0x3a, 0x4a, 0x6a, 0xb0};
  QVariantList theme_palette_;
  QColor theme_ui_bg_{0x16, 0x16, 0x1c};
  QColor theme_ui_fg_{0xe5, 0xe5, 0xe5};
  QColor theme_ui_muted_{0x8a, 0x8a, 0x94};
  QColor theme_ui_border_{0x3a, 0x3a, 0x48};
  QColor theme_ui_accent_{0x7a, 0xa2, 0xf0};
  QColor theme_ui_error_{0xe0, 0x5b, 0x5b};
  QColor theme_ui_warning_{0xe0, 0xb0, 0x40};
  QColor theme_ui_success_{0x5c, 0xb8, 0x5c};
  QColor theme_chrome_bg_{0x22, 0x22, 0x26};
  QColor theme_surface_{0x30, 0x30, 0x33};
  QColor theme_surface_hover_{0x3e, 0x3f, 0x44};
  QColor theme_surface_active_{0x2a, 0x35, 0x50};
  QColor theme_accent_tint_{0x2a, 0x35, 0x50};
  QString terminal_font_family_ = QStringLiteral("monospace");
  qreal terminal_font_size_ = 14.0;
  qreal font_zoom_ = 0.0;
  qreal terminal_line_height_ = 1.15;
  bool terminal_ligatures_ = true;
  qreal terminal_padding_ = 10.0;
  int terminal_scrollback_lines_ = 10000;
  QString terminal_cursor_shape_ = QStringLiteral("block");
  bool terminal_cursor_blink_ = true;
  bool terminal_copy_on_select_ = false;
  bool terminal_visual_bell_ = true;
  qreal window_opacity_ = 1.0;
  qreal background_opacity_ = 1.0;
  qreal ui_scale_ = 1.0;
  bool window_blur_ = false;
  int window_corner_radius_ = 10;
  QString window_state_path_;
  bool serial_dialog_open_ = false;
  QString serial_state_path_;
  QVariantMap serial_last_;
  bool ssh_dialog_open_ = false;
  QString ssh_state_path_;
  QString ssh_config_dir_;
  QSize window_size_{960, 600};
  bool window_maximized_ = false;
  SettingsController* settings_controller_ = nullptr;
  bool settings_open_ = false;
  std::vector<WindowEntry> windows_;
};

}  // namespace prism::app

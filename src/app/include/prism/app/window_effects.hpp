// SPDX-License-Identifier: MIT
// Prism app — window effects (PLAN.md T6.3): opacity, background blur hints,
// rounded corners and CSD/SSD detection.
#pragma once

#include <QObject>
#include <QPointer>
#include <QRegion>
#include <QSize>
#include <QString>

class QWindow;

namespace prism::app {

enum class DecorationMode {
  None,        ///< frameless or headless platform
  ServerSide,  ///< compositor/WM titlebar (X11)
  ClientSide,  ///< client-negociated decoration (Wayland xdg-decoration/CSD)
};

/// Qt-rounded rectangle mask for a window of `size` with `radius` pixels.
/// A zero/negative radius (or a non-positive size) yields an empty region.
QRegion roundedWindowRegion(const QSize& size, int radius);

/// Decoration mode implied by the platform + window flags (no window needed
/// for the platform part; pass nullptr for platform-only detection).
DecorationMode windowDecorationMode(const QWindow* window);
/// Pure platform/flags variant of windowDecorationMode (used by tests).
DecorationMode decorationModeFor(const QString& platform_name, bool frameless,
                                  bool popup_or_tooltip);
QString decorationModeName(DecorationMode mode);
/// Pure blur-hint backend selection: "disabled", "kwin-x11",
/// "hyprland-rule", "kwin-wayland-rule" or "none".
QString blurBackendFor(const QString& platform_name, const QString& desktop_env, bool blur);

/// Per-window effects controller. Attach with WindowEffects::ensure(window),
/// then configure with apply(). All effects are best-effort hints:
///  - opacity: QWindow::setOpacity on X11/offscreen; on Wayland the plugin
///    does not support it, so QML applies window opacity instead;
///  - blur: `_KDE_NET_WM_BLUR_BEHIND_REGION` on X11/KWin; on Hyprland/KWin
///    Wayland the documented window rule hints are used (see docs/QA.md);
///  - rounded corners: QWindow mask on X11/headless; Wayland compositors own
///    outer corners (Hyprland rounds by default);
///  - decorations: X11 keeps WM SSD, Wayland relies on xdg-decoration (CSD or
///    SSD negotiated with the compositor).
class WindowEffects : public QObject {
  Q_OBJECT
 public:
  explicit WindowEffects(QWindow* window, QObject* parent = nullptr);

  /// Find the WindowEffects attached to `window` or create one.
  static WindowEffects* ensure(QWindow* window);

  void apply(qreal opacity, bool blur, int corner_radius = 10,
             bool prefer_client_side = false);

  qreal opacity() const { return opacity_; }
  bool blur() const { return blur_; }
  int cornerRadius() const { return corner_radius_; }
  bool preferClientSideDecorations() const { return prefer_csd_; }
  /// The mask currently set on the window (empty when disabled/unsupported).
  QRegion currentMask() const { return mask_; }
  /// Which blur hint path is active: "disabled", "kwin-x11",
  /// "hyprland-rule", "kwin-wayland-rule" or "none".
  QString blurBackend() const;
  DecorationMode decorationMode() const { return windowDecorationMode(window_); }

 signals:
  void changed();

 private slots:
  void updateMask();

 private:
  void applyBlurHint();
  void applyDecoration();

  QPointer<QWindow> window_;
  qreal opacity_ = 1.0;
  bool blur_ = false;
  int corner_radius_ = 0;
  bool prefer_csd_ = false;
  QRegion mask_;
};

}  // namespace prism::app

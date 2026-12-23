// SPDX-License-Identifier: MIT
#include "prism/app/window_effects.hpp"

#include <QColor>
#include <QGuiApplication>
#include <QPainterPath>
#include <QPolygon>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#ifdef PRISM_HAVE_XCB
#include <xcb/xcb.h>
#endif

namespace prism::app {

namespace {

bool isWaylandPlatform() {
  const QString p = QGuiApplication::platformName();
  return p.startsWith(QStringLiteral("wayland"));
}

bool isX11Platform() {
  const QString p = QGuiApplication::platformName();
  return p.startsWith(QStringLiteral("xcb"));
}

bool isMaximizedOrFullscreen(const QWindow* window) {
  if (window == nullptr) return false;
  const Qt::WindowStates states = window->windowStates();
  return states.testFlag(Qt::WindowMaximized) || states.testFlag(Qt::WindowFullScreen);
}

}  // namespace

QRegion roundedWindowRegion(const QSize& size, int radius) {
  if (size.width() <= 0 || size.height() <= 0 || radius <= 0) return {};
  const int r = std::min<int>(radius, std::min(size.width(), size.height()) / 2);
  // Build a polygon following the four quarter-circle corners. A polygon
  // region rasterizes inclusively enough for a window mask and avoids needing
  // a QPainterPath clip.
  constexpr int kSegments = 12;
  const double dx = size.width() - 2.0 * r;
  const double dy = size.height() - 2.0 * r;
  QPolygon poly;
  auto arc = [&](double cx, double cy, double start_deg) {
    for (int i = 0; i <= kSegments; ++i) {
      const double a = (start_deg + 90.0 * i / kSegments) * M_PI / 180.0;
      poly << QPoint(static_cast<int>(std::lround(cx + r * std::cos(a))),
                      static_cast<int>(std::lround(cy + r * std::sin(a))));
    }
  };
  // Top-left: 180 -> 270 deg, top-right: 270 -> 360, bottom-right: 0 -> 90,
  // bottom-left: 90 -> 180 (Qt y grows downwards).
  arc(r, r, 180.0);
  arc(r + dx, r, 270.0);
  arc(r + dx, r + dy, 0.0);
  arc(r, r + dy, 90.0);
  return QRegion(poly, Qt::WindingFill);
}

DecorationMode decorationModeFor(const QString& platform_name, bool frameless,
                                  bool popup_or_tooltip) {
  if (frameless || popup_or_tooltip) return DecorationMode::None;
  if (platform_name.startsWith(QStringLiteral("wayland"))) return DecorationMode::ClientSide;
  if (platform_name.startsWith(QStringLiteral("xcb"))) return DecorationMode::ServerSide;
  return DecorationMode::None;
}

DecorationMode windowDecorationMode(const QWindow* window) {
  if (window == nullptr) return DecorationMode::None;
  const bool popup_or_tooltip =
      window->flags().testFlag(Qt::Popup) || window->flags().testFlag(Qt::ToolTip);
  return decorationModeFor(QGuiApplication::platformName(),
                           window->flags().testFlag(Qt::FramelessWindowHint), popup_or_tooltip);
}

QString decorationModeName(DecorationMode mode) {
  switch (mode) {
    case DecorationMode::ServerSide: return QStringLiteral("ssd");
    case DecorationMode::ClientSide: return QStringLiteral("csd");
    case DecorationMode::None: return QStringLiteral("none");
  }
  return QStringLiteral("none");
}

WindowEffects::WindowEffects(QWindow* window, QObject* parent)
    : QObject(parent), window_(window) {
  if (window_ != nullptr) {
    connect(window_, &QWindow::widthChanged, this, [this]() {
      updateMask();
      if (blur_) applyBlurHint();
    });
    connect(window_, &QWindow::heightChanged, this, [this]() {
      updateMask();
      if (blur_) applyBlurHint();
    });
    connect(window_, &QWindow::visibilityChanged, this, [this]() { updateMask(); });
    connect(window_, &QWindow::windowStateChanged, this, [this]() { updateMask(); });
  }
}

WindowEffects* WindowEffects::ensure(QWindow* window) {
  if (window == nullptr) return nullptr;
  if (auto* existing = window->findChild<WindowEffects*>(QString(), Qt::FindDirectChildrenOnly)) {
    return existing;
  }
  return new WindowEffects(window, window);
}

void WindowEffects::apply(qreal opacity, bool blur, int corner_radius,
                          bool prefer_client_side) {
  const qreal o = std::clamp<qreal>(opacity, 0.1, 1.0);
  const int r = std::clamp(corner_radius, 0, 64);
  const bool dirty = !qFuzzyCompare(opacity_ + 1.0, o + 1.0) || blur_ != blur ||
                     corner_radius_ != r || prefer_csd_ != prefer_client_side;
  opacity_ = o;
  blur_ = blur;
  corner_radius_ = r;
  prefer_csd_ = prefer_client_side;

  if (window_ != nullptr && !isWaylandPlatform()) {
    // The Wayland platform plugin does not support QWindow::setOpacity
    // (it warns "This plugin does not support setting window opacity" and
    // ignores the call). There, opacity is applied in QML instead (the
    // shell root item's opacity, gated by AppController::windowOpacityNative).
    // X11/offscreen keep the native path.
    window_->setOpacity(opacity_);
  }
  applyBlurHint();
  applyDecoration();
  updateMask();
  if (dirty) emit changed();
}

void WindowEffects::applyBlurHint() {
  if (window_ == nullptr) return;
  window_->setProperty("prismBlurRequested", blur_);
#ifdef PRISM_HAVE_XCB
  if (isX11Platform()) {
    auto* app = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    if (app != nullptr) {
      xcb_connection_t* conn = app->connection();
      const xcb_window_t xid = static_cast<xcb_window_t>(window_->winId());
      static const char kAtomName[] = "_KDE_NET_WM_BLUR_BEHIND_REGION";
      if (conn != nullptr && xid != 0) {
        if (blur_) {
          xcb_intern_atom_cookie_t cookie =
              xcb_intern_atom(conn, 0, sizeof(kAtomName) - 1, kAtomName);
          xcb_intern_atom_reply_t* reply = xcb_intern_atom_reply(conn, cookie, nullptr);
          const xcb_atom_t atom =
              reply != nullptr ? reply->atom : static_cast<xcb_atom_t>(XCB_ATOM_NONE);
          if (reply != nullptr) free(reply);
          if (atom != XCB_ATOM_NONE) {
            const quint32 region[4] = {0, 0, static_cast<quint32>(std::max(1, window_->width())),
                                       static_cast<quint32>(std::max(1, window_->height()))};
            xcb_change_property(conn, XCB_PROP_MODE_REPLACE, xid, atom, XCB_ATOM_CARDINAL, 32, 4,
                                region);
            xcb_flush(conn);
          }
        } else {
          xcb_intern_atom_cookie_t cookie =
              xcb_intern_atom(conn, 0, sizeof(kAtomName) - 1, kAtomName);
          xcb_intern_atom_reply_t* reply = xcb_intern_atom_reply(conn, cookie, nullptr);
          if (reply != nullptr) {
            if (reply->atom != static_cast<xcb_atom_t>(XCB_ATOM_NONE)) {
              xcb_delete_property(conn, xid, reply->atom);
              xcb_flush(conn);
            }
            free(reply);
          }
        }
      }
    }
  }
#endif
}

void WindowEffects::applyDecoration() {
  if (window_ == nullptr) return;
  // X11: keep WM server-side decorations unless the caller explicitly asks
  // for client-side handling (in which case we still avoid forcing frameless
  // here; CSD chrome is negotiated by the compositor/Qt on Wayland).
  if (isWaylandPlatform()) {
    window_->setProperty("prismDecorationPreference", prefer_csd_ ? "csd" : "auto");
  } else if (isX11Platform()) {
    window_->setProperty("prismDecorationPreference", prefer_csd_ ? "csd-requested" : "ssd");
  } else {
    window_->setProperty("prismDecorationPreference", "none");
  }
}

void WindowEffects::updateMask() {
  if (window_ == nullptr) return;
  QRegion next;
  const bool masked = corner_radius_ > 0 && !isWaylandPlatform() &&
                      !isMaximizedOrFullscreen(window_) && window_->isVisible();
  if (masked) {
    next = roundedWindowRegion(window_->size(), corner_radius_);
  }
  if (next == mask_) return;
  mask_ = next;
  window_->setMask(mask_);
}

QString blurBackendFor(const QString& platform_name, const QString& desktop_env, bool blur) {
  if (!blur) return QStringLiteral("disabled");
  if (platform_name.startsWith(QStringLiteral("xcb"))) return QStringLiteral("kwin-x11");
  if (platform_name.startsWith(QStringLiteral("wayland"))) {
    const QString desktop = desktop_env.toUpper();
    if (desktop.contains(QStringLiteral("HYPRLAND"))) return QStringLiteral("hyprland-rule");
    if (desktop.contains(QStringLiteral("KDE"))) return QStringLiteral("kwin-wayland-rule");
  }
  return QStringLiteral("none");
}

QString WindowEffects::blurBackend() const {
  return blurBackendFor(QGuiApplication::platformName(),
                        QString::fromLocal8Bit(qgetenv("XDG_CURRENT_DESKTOP")), blur_);
}

}  // namespace prism::app

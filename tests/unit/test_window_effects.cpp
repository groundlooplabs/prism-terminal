// SPDX-License-Identifier: MIT
// Window effects tests (T6.3): rounded region geometry, opacity, blur hint
// selection, mask lifecycle and CSD/SSD decoration detection.
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QVariant>
#include <QWindow>

#include "prism/app/window_effects.hpp"

using namespace prism::app;

TEST_CASE("WindowEffects: rounded region geometry", "[window][effects]") {
  const QRegion r = roundedWindowRegion(QSize(100, 60), 12);
  REQUIRE_FALSE(r.isEmpty());
  REQUIRE(r.contains(QPoint(50, 30)));
  REQUIRE(r.contains(QPoint(50, 0)));
  REQUIRE(r.contains(QPoint(50, 59)));
  REQUIRE(r.contains(QPoint(0, 30)));
  REQUIRE(r.contains(QPoint(99, 30)));
  REQUIRE_FALSE(r.contains(QPoint(0, 0)));
  REQUIRE_FALSE(r.contains(QPoint(99, 0)));
  REQUIRE_FALSE(r.contains(QPoint(0, 59)));
  REQUIRE_FALSE(r.contains(QPoint(99, 59)));
  REQUIRE_FALSE(r.contains(QPoint(1, 1)));

  // Radius clamps to half the smaller side and zero/negative/empty yields none.
  REQUIRE_FALSE(roundedWindowRegion(QSize(40, 40), 100).isEmpty());
  REQUIRE(roundedWindowRegion(QSize(40, 40), 0).isEmpty());
  REQUIRE(roundedWindowRegion(QSize(40, 40), -5).isEmpty());
  REQUIRE(roundedWindowRegion(QSize(0, 40), 8).isEmpty());
  REQUIRE(roundedWindowRegion(QSize(40, 0), 8).isEmpty());
  REQUIRE(roundedWindowRegion(QSize(4, 4), 1).contains(QPoint(2, 2)));
}

TEST_CASE("WindowEffects: decoration and blur backend selection", "[window][effects]") {
  REQUIRE(decorationModeFor("xcb", false, false) == DecorationMode::ServerSide);
  REQUIRE(decorationModeFor("wayland", false, false) == DecorationMode::ClientSide);
  REQUIRE(decorationModeFor("offscreen", false, false) == DecorationMode::None);
  REQUIRE(decorationModeFor("wayland", true, false) == DecorationMode::None);
  REQUIRE(decorationModeFor("xcb", false, true) == DecorationMode::None);
  REQUIRE(decorationModeName(DecorationMode::ServerSide) == "ssd");
  REQUIRE(decorationModeName(DecorationMode::ClientSide) == "csd");
  REQUIRE(decorationModeName(DecorationMode::None) == "none");

  REQUIRE(blurBackendFor("xcb", "", false) == "disabled");
  REQUIRE(blurBackendFor("xcb", "", true) == "kwin-x11");
  REQUIRE(blurBackendFor("wayland", "Hyprland", true) == "hyprland-rule");
  REQUIRE(blurBackendFor("wayland", "KDE", true) == "kwin-wayland-rule");
  REQUIRE(blurBackendFor("wayland", "GNOME", true) == "none");
  REQUIRE(blurBackendFor("offscreen", "Hyprland", true) == "none");
}

TEST_CASE("WindowEffects: applies opacity, blur hint and corner mask lifecycle",
          "[window][effects]") {
  QWindow window;
  window.resize(200, 100);
  window.show();
  QCoreApplication::processEvents();
  REQUIRE(window.isVisible());

  WindowEffects* fx = WindowEffects::ensure(&window);
  REQUIRE(fx != nullptr);
  REQUIRE(WindowEffects::ensure(&window) == fx);

  int changes = 0;
  QObject::connect(fx, &WindowEffects::changed, [&] { ++changes; });
  fx->apply(0.75, true, 12, false);
  REQUIRE(changes == 1);
  REQUIRE(fx->opacity() == Approx(0.75));
  REQUIRE(fx->blur());
  REQUIRE(fx->cornerRadius() == 12);
  REQUIRE_FALSE(fx->preferClientSideDecorations());
  REQUIRE(window.opacity() == Approx(0.75));
  REQUIRE(window.property("prismBlurRequested").toBool());
  REQUIRE(fx->blurBackend() == "none");  // offscreen platform
  REQUIRE(window.property("prismDecorationPreference").toString() == "none");

  // Corner mask is installed on the visible normal window: corners are removed
  // and the interior stays inside the region.
  const QRegion mask = fx->currentMask();
  REQUIRE_FALSE(mask.isEmpty());
  REQUIRE(mask.contains(QPoint(100, 50)));
  REQUIRE_FALSE(mask.contains(QPoint(0, 0)));
  REQUIRE_FALSE(mask.contains(QPoint(199, 0)));
  REQUIRE(window.mask().contains(QPoint(100, 50)));
  REQUIRE_FALSE(window.mask().contains(QPoint(0, 0)));

  // Idempotent apply does not emit changed again.
  fx->apply(0.75, true, 12, false);
  REQUIRE(changes == 1);

  // Resize rebuilds the mask at the new size.
  window.resize(300, 140);
  QCoreApplication::processEvents();
  REQUIRE(fx->currentMask().boundingRect().width() >= 290);

  // Maximized windows drop the rounded mask.
  window.setWindowState(Qt::WindowMaximized);
  QCoreApplication::processEvents();
  REQUIRE(fx->currentMask().isEmpty());
  window.setWindowState(Qt::WindowNoState);
  QCoreApplication::processEvents();
  if (window.isVisible()) {
    REQUIRE_FALSE(fx->currentMask().isEmpty());
  }

  // Disabling blur clears the hint; zero radius clears the mask.
  fx->apply(1.0, false, 0, true);
  REQUIRE(changes == 2);
  REQUIRE_FALSE(fx->blur());
  REQUIRE(fx->cornerRadius() == 0);
  REQUIRE(fx->preferClientSideDecorations());
  REQUIRE(window.opacity() == Approx(1.0));
  REQUIRE_FALSE(window.property("prismBlurRequested").toBool());
  REQUIRE(fx->currentMask().isEmpty());
  REQUIRE(window.mask().isEmpty());

  // Clamping.
  fx->apply(5.0, false, 999, false);
  REQUIRE(fx->opacity() == Approx(1.0));
  REQUIRE(fx->cornerRadius() == 64);
  fx->apply(0.0, false, -5, false);
  REQUIRE(fx->opacity() == Approx(0.1));
  REQUIRE(fx->cornerRadius() == 0);
  window.close();
}

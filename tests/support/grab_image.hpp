// SPDX-License-Identifier: MIT
// Window screenshots for UI tests.
#pragma once

#include <QColor>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QPainter>
#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QQuickWindow>
#include <QSharedPointer>

namespace prism::test {

/// Render the window's content into a texture and return it. Unlike
/// QQuickWindow::grabWindow() this does not read back the window surface, which
/// is blank for never-mapped offscreen windows on software OpenGL (llvmpipe).
/// Returns a null image on failure.
inline QImage grab_window(QQuickWindow& window, int timeout_ms = 5000) {
  const QSharedPointer<QQuickItemGrabResult> result = window.contentItem()->grabToImage();
  if (!result) return {};
  bool ready = false;
  QObject::connect(result.data(), &QQuickItemGrabResult::ready, result.data(),
                   [&ready] { ready = true; });
  window.update();
  QElapsedTimer timer;
  timer.start();
  while (!ready && timer.elapsed() < timeout_ms) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
  }
  if (!ready || result->image().isNull()) return {};
  // The window's clear color is not part of the item tree.
  QImage out(result->image().size(), QImage::Format_ARGB32_Premultiplied);
  out.fill(window.color());
  QPainter painter(&out);
  painter.drawImage(0, 0, result->image());
  painter.end();
  return out;
}

}  // namespace prism::test

// SPDX-License-Identifier: MIT
#include <QMetaType>
#include <QtQml>

#include "prism/render/terminal_view.hpp"
#include "prism/session/session.hpp"
#include "prism/session/workspace.hpp"

namespace prism::render {

void registerQmlTypes() {
  qmlRegisterUncreatableType<session::Session>("Prism", 1, 0, "Session",
                                               QStringLiteral("Session is created in C++"));
  qmlRegisterUncreatableType<session::Workspace>("Prism", 1, 0, "Workspace",
                                                  QStringLiteral("Workspace is created in C++"));
  qmlRegisterUncreatableType<session::PanesModel>("Prism", 1, 0, "PanesModel",
                                                  QStringLiteral("Model owned by Workspace"));
  qmlRegisterUncreatableType<session::DividersModel>("Prism", 1, 0, "DividersModel",
                                                     QStringLiteral("Model owned by Workspace"));
  qmlRegisterType<TerminalView>("Prism", 1, 0, "TerminalView");
}

}  // namespace prism::render

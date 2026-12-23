// SPDX-License-Identifier: MIT
// Workspace tests: tabs, splits, focus, zoom, dividers, close/undo grace,
// bell/rename/reorder, state save/restore with cwd (T3.2/T3.4).
#include <catch2/catch.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QThread>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "prism/session/workspace.hpp"

using namespace prism::session;

namespace {

bool wait_until(const std::function<bool()>& pred, int timeout_ms = 5000) {
  QElapsedTimer timer;
  timer.start();
  while (!pred()) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    if (timer.elapsed() > timeout_ms) return false;
    QThread::msleep(1);
  }
  QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
  return true;
}

prism::pty::Profile alive_profile() {
  prism::pty::Profile p;
  p.shell = "/bin/sh";
  p.args = {"-c", "read x"};
  return p;
}

std::string snapshot_text(Session* s) {
  if (s == nullptr || !s->snapshot()) return {};
  std::string out;
  for (const auto& row : s->snapshot()->view) {
    std::string line;
    for (const auto& cell : row.cells) {
      if (cell.is_continuation()) continue;
      if (cell.codepoint != 0) prism::vtcore::append_utf8(line, cell.codepoint);
      if (cell.combining != 0) prism::vtcore::append_utf8(line, cell.combining);
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    out += line;
    out += '\n';
  }
  return out;
}

QVariantMap find_pane(const Workspace& w, std::uint32_t sid) {
  for (const QVariant& v : w.panes()) {
    const QVariantMap m = v.toMap();
    if (m.value("sessionId").toUInt() == sid) return m;
  }
  return {};
}

}  // namespace

TEST_CASE("Workspace: tabs lifecycle, rename, reorder, bell", "[workspace]") {
  Workspace w;
  prism::pty::Profile bell_profile;
  bell_profile.shell = "/bin/sh";
  bell_profile.args = {"-c", "read x; printf '\\007'; read y"};
  w.setDefaultProfile(bell_profile);
  REQUIRE(w.tabCount() == 0);
  REQUIRE(w.activeTab() == -1);
  REQUIRE(w.activeSession() == nullptr);
  REQUIRE(w.activeTitle() == "Prism");
  REQUIRE(w.panes().empty());
  REQUIRE(w.dividers().empty());

  int layout_signals = 0;
  int bell_signals = 0;
  int active_signals = 0;
  QObject::connect(&w, &Workspace::layoutChanged, [&]() { ++layout_signals; });
  QObject::connect(&w, &Workspace::tabBell, [&](int) { ++bell_signals; });
  QObject::connect(&w, &Workspace::activeSessionChanged, [&]() { ++active_signals; });

  const int tab0 = w.newTab();
  REQUIRE(tab0 == 0);
  REQUIRE(w.tabCount() == 1);
  REQUIRE(w.activeTab() == 0);
  REQUIRE(layout_signals > 0);
  REQUIRE(w.activeSession() != nullptr);
  REQUIRE(w.sessionById(1) == w.activeSession());
  QVariantList tabs = w.tabs();
  REQUIRE(tabs.size() == 1);
  REQUIRE(tabs[0].toMap()["active"].toBool());
  // No title/cwd yet: the tab falls back to the shell name, never blank.
  REQUIRE(tabs[0].toMap()["title"].toString() == "sh");
  QVariantList panes = w.panes();
  REQUIRE(panes.size() == 1);
  REQUIRE(panes[0].toMap()["focused"].toBool());
  REQUIRE(panes[0].toMap()["x"].toDouble() == Approx(0.0));
  REQUIRE(panes[0].toMap()["w"].toDouble() == Approx(1.0));
  REQUIRE(panes[0].toMap()["session"].value<QObject*>() == w.activeSession());
  REQUIRE(panes[0].toMap()["sessionId"].toUInt() == 1);

  // New tabs and active switching.
  REQUIRE(w.newTab() == 1);
  REQUIRE(w.newTab() == 2);
  REQUIRE(w.tabCount() == 3);
  REQUIRE(w.activeTab() == 2);
  REQUIRE(w.activeSession() == w.sessionById(3));
  w.setActiveTab(0);
  REQUIRE(w.activeTab() == 0);
  w.nextTab();
  REQUIRE(w.activeTab() == 1);
  w.nextTab();
  REQUIRE(w.activeTab() == 2);
  w.nextTab();
  REQUIRE(w.activeTab() == 0);
  w.prevTab();
  REQUIRE(w.activeTab() == 2);
  w.setActiveTab(99);  // out of range ignored
  REQUIRE(w.activeTab() == 2);

  // Rename.
  w.renameTab(1, "Build");
  REQUIRE(w.tabs()[1].toMap()["title"].toString() == "Build");
  w.renameTab(1, "");  // back to automatic title
  REQUIRE(w.tabs()[1].toMap()["title"].toString() == "sh");
  w.renameTab(-1, "x");
  REQUIRE(w.tabCount() == 3);

  // Reorder: active tab is 2 (third tab). Move tab 2 to position 0; the
  // active tab follows it.
  w.moveTab(2, 0);
  REQUIRE(w.activeTab() == 0);
  REQUIRE(w.activeSession() == w.sessionById(3));
  w.moveTab(0, 1);  // active follows to index 1
  REQUIRE(w.activeTab() == 1);
  REQUIRE(w.activeSession() == w.sessionById(3));
  w.moveTab(0, 99);  // ignored
  w.moveTab(2, 2);   // no-op
  REQUIRE(w.tabCount() == 3);

  // Bell on a background tab sets badge and emits tabBell; activating clears.
  // After the reorders above the tabs are [A(session 1), C(session 3), B(session 2)]
  // and the active tab is 1. Activate tab 0 so tab 2 is in the background.
  w.setActiveTab(0);
  Session* bg = w.sessionById(2);
  REQUIRE(bg != nullptr);
  REQUIRE(w.tabs()[2].toMap()["bell"].toBool() == false);
  bg->write("\n");  // completes `read x`; the script then prints BEL
  REQUIRE(wait_until([&] { return bell_signals > 0; }));
  REQUIRE(w.tabs()[2].toMap()["bell"].toBool());
  REQUIRE_FALSE(w.tabs()[0].toMap()["bell"].toBool());
  w.setActiveTab(2);
  REQUIRE_FALSE(w.tabs()[2].toMap()["bell"].toBool());
  REQUIRE(active_signals > 0);

  // Closing tabs adjusts the active index.
  w.setActiveTab(1);
  w.closeTab(0);  // closing a tab before active shifts active left
  REQUIRE(w.tabCount() == 2);
  REQUIRE(w.activeTab() == 0);
  w.setActiveTab(w.tabCount() - 1);
  w.closeTab(w.tabCount() - 1);  // closing the last tab moves active back
  REQUIRE(w.tabCount() == 1);
  REQUIRE(w.activeTab() == 0);
  w.closeTab(0);
  REQUIRE(w.tabCount() == 0);
  REQUIRE(w.activeTab() == -1);
  REQUIRE(w.activeSession() == nullptr);
  REQUIRE(w.panes().empty());
}

TEST_CASE("Workspace: splits, geometry, focus, zoom and dividers", "[workspace]") {
  Workspace w;
  w.setDefaultProfile(alive_profile());
  w.newTab();
  const std::uint32_t sid1 = 1;
  Session* s1 = w.activeSession();
  REQUIRE(s1 != nullptr);

  // Split right: sid1 | sid2.
  const std::uint32_t sid2 = w.splitFocused(true);
  REQUIRE(sid2 == 2);
  REQUIRE(w.activeSession() == w.sessionById(sid2));
  REQUIRE(w.panes().size() == 2);
  {
    const auto p1 = find_pane(w, sid1);
    const auto p2 = find_pane(w, sid2);
    REQUIRE(p1.value("x").toDouble() == Approx(0.0));
    REQUIRE(p1.value("w").toDouble() == Approx(0.5));
    REQUIRE_FALSE(p1.value("focused").toBool());
    REQUIRE(p2.value("x").toDouble() == Approx(0.5));
    REQUIRE(p2.value("w").toDouble() == Approx(0.5));
    REQUIRE(p2.value("focused").toBool());
  }
  REQUIRE(w.dividers().size() == 1);
  {
    const auto d = w.dividers()[0].toMap();
    REQUIRE(d.value("dir").toString() == "h");
    REQUIRE(d.value("ratio").toDouble() == Approx(0.5));
    REQUIRE(d.value("nodeId").toUInt() != 0);
  }
  const std::uint32_t root_split = w.dividers()[0].toMap().value("nodeId").toUInt();

  // Split sid2 down: sid1 | (sid2 / sid3).
  const std::uint32_t sid3 = w.splitPane(sid2, false);
  REQUIRE(sid3 == 3);
  REQUIRE(w.panes().size() == 3);
  REQUIRE(w.dividers().size() == 2);
  {
    const auto p2 = find_pane(w, sid2);
    const auto p3 = find_pane(w, sid3);
    REQUIRE(p2.value("x").toDouble() == Approx(0.5));
    REQUIRE(p2.value("y").toDouble() == Approx(0.0));
    REQUIRE(p2.value("w").toDouble() == Approx(0.5));
    REQUIRE(p2.value("h").toDouble() == Approx(0.5));
    REQUIRE(p3.value("x").toDouble() == Approx(0.5));
    REQUIRE(p3.value("y").toDouble() == Approx(0.5));
    REQUIRE(p3.value("h").toDouble() == Approx(0.5));
    REQUIRE(p3.value("focused").toBool());
  }

  // Invalid splits.
  REQUIRE(w.splitPane(999, true) == 0);
  REQUIRE(w.splitPane(0, true) == 0);

  // Geometric focus navigation.
  w.focusDirection(0);  // left from sid3 -> sid1
  REQUIRE(w.activeSession() == w.sessionById(sid1));
  w.focusDirection(1);  // right from sid1 -> top-right (sid2)
  REQUIRE(w.activeSession() == w.sessionById(sid2));
  w.focusDirection(3);  // down -> sid3
  REQUIRE(w.activeSession() == w.sessionById(sid3));
  w.focusDirection(2);  // up -> sid2
  REQUIRE(w.activeSession() == w.sessionById(sid2));
  w.focusDirection(0);  // left -> sid1
  REQUIRE(w.activeSession() == w.sessionById(sid1));
  w.focusDirection(0);  // no movement
  REQUIRE(w.activeSession() == w.sessionById(sid1));

  // Focus next cycles through layout order (sid1 -> sid2 -> sid3 -> sid1).
  w.focusNextPane();
  REQUIRE(w.activeSession() == w.sessionById(sid2));
  w.focusNextPane();
  REQUIRE(w.activeSession() == w.sessionById(sid3));
  w.focusNextPane();
  REQUIRE(w.activeSession() == w.sessionById(sid1));
  w.focusPane(sid3);
  REQUIRE(w.activeSession() == w.sessionById(sid3));

  // Zoom: only the zoomed pane is visible, no dividers.
  w.zoomPane(sid2);
  REQUIRE(w.panes().size() == 1);
  {
    const auto p = w.panes()[0].toMap();
    REQUIRE(p.value("sessionId").toUInt() == sid2);
    REQUIRE(p.value("x").toDouble() == Approx(0.0));
    REQUIRE(p.value("y").toDouble() == Approx(0.0));
    REQUIRE(p.value("w").toDouble() == Approx(1.0));
    REQUIRE(p.value("h").toDouble() == Approx(1.0));
    REQUIRE(p.value("zoomed").toBool());
  }
  REQUIRE(w.dividers().empty());
  REQUIRE(w.activeSession() == w.sessionById(sid2));
  w.zoomPane(sid2);  // toggle off
  REQUIRE(w.panes().size() == 3);
  REQUIRE(w.dividers().size() == 2);

  // Dividers clamp and update pane geometry.
  w.setDivider(root_split, 0.3);
  REQUIRE(w.dividers()[0].toMap().value("ratio").toDouble() == Approx(0.3));
  REQUIRE(find_pane(w, sid1).value("w").toDouble() == Approx(0.3));
  REQUIRE(find_pane(w, sid2).value("x").toDouble() == Approx(0.3));
  REQUIRE(find_pane(w, sid2).value("w").toDouble() == Approx(0.7));
  w.setDivider(root_split, 5.0);
  REQUIRE(w.dividers()[0].toMap().value("ratio").toDouble() == Approx(0.9));
  w.setDivider(root_split, -1.0);
  REQUIRE(w.dividers()[0].toMap().value("ratio").toDouble() == Approx(0.1));
  w.setDivider(9999, 0.5);  // unknown node ignored
  REQUIRE(w.dividers()[0].toMap().value("ratio").toDouble() == Approx(0.1));
}

TEST_CASE("Workspace: close pane undo grace period and last-pane close", "[workspace]") {
  Workspace w;
  w.setDefaultProfile(alive_profile());
  w.setUndoGraceMs(5000);
  w.newTab();
  const std::uint32_t sid1 = 1;
  const std::uint32_t sid2 = w.splitFocused(true);
  const std::uint32_t sid3 = w.splitFocused(false);
  REQUIRE(w.panes().size() == 3);
  REQUIRE(w.canUndoClosePane() == false);

  // Close focused (sid3): disappears immediately, session kept for undo.
  w.closePane(sid3);
  REQUIRE(w.panes().size() == 2);
  REQUIRE(w.sessionById(sid3) != nullptr);
  REQUIRE(w.canUndoClosePane());
  REQUIRE(w.activeSession() == w.sessionById(sid2));

  // Undo restores the pane and focus.
  REQUIRE(w.undoClosePane());
  REQUIRE(w.canUndoClosePane() == false);
  REQUIRE(w.panes().size() == 3);
  REQUIRE(w.sessionById(sid3) != nullptr);
  REQUIRE(w.activeSession() == w.sessionById(sid3));
  // Second undo does nothing.
  REQUIRE_FALSE(w.undoClosePane());

  // Grace period expiry destroys the closed session.
  w.setUndoGraceMs(50);
  w.closePane(sid2);
  REQUIRE(w.panes().size() == 2);
  REQUIRE(w.sessionById(sid2) != nullptr);
  REQUIRE(w.canUndoClosePane());
  REQUIRE(wait_until([&] { return !w.canUndoClosePane(); }, 2000));
  REQUIRE(w.sessionById(sid2) == nullptr);
  REQUIRE_FALSE(w.undoClosePane());
  REQUIRE(w.panes().size() == 2);

  // Closing another pane before the grace period expires finalizes the first.
  w.setUndoGraceMs(5000);
  const std::uint32_t sid4 = w.splitPane(sid1, false);
  REQUIRE(sid4 != 0);
  const std::uint32_t sid5 = w.splitPane(sid4, true);
  REQUIRE(sid5 != 0);
  REQUIRE(w.panes().size() == 4);
  w.closePane(sid5);
  REQUIRE(w.canUndoClosePane());
  REQUIRE(w.sessionById(sid5) != nullptr);
  w.closePane(sid4);
  // The first pending close (sid5) was finalized.
  REQUIRE(w.sessionById(sid5) == nullptr);
  REQUIRE(w.sessionById(sid4) != nullptr);
  REQUIRE(w.canUndoClosePane());
  REQUIRE(w.undoClosePane());
  REQUIRE(w.panes().size() == 3);
  REQUIRE(w.sessionById(sid4) != nullptr);

  // Closing the last pane of a secondary tab closes the tab (no undo).
  w.newTab();
  REQUIRE(w.tabCount() == 2);
  const std::uint32_t single = w.panes()[0].toMap()["sessionId"].toUInt();
  REQUIRE(w.sessionById(single) != nullptr);
  w.closePane(single);
  REQUIRE(w.tabCount() == 1);
  REQUIRE(w.sessionById(single) == nullptr);
  REQUIRE_FALSE(w.canUndoClosePane());

  // Closing every pane of the remaining tab empties the workspace.
  while (w.tabCount() > 0) {
    const std::uint32_t last = w.panes()[0].toMap()["sessionId"].toUInt();
    w.closePane(last);
  }
  REQUIRE(w.tabCount() == 0);
  REQUIRE(w.activeTab() == -1);
  REQUIRE(w.activeTitle() == "Prism");
  (void)sid1;
}

TEST_CASE("Workspace: session title updates tab title", "[workspace]") {
  Workspace w;
  prism::pty::Profile p;
  p.shell = "/bin/sh";
  p.args = {"-c", "printf '\\033]0;My Shell Title\\007'; read x"};
  w.setDefaultProfile(p);
  w.newTab();
  REQUIRE(wait_until([&] { return w.tabs()[0].toMap()["title"].toString() == "My Shell Title"; }));
  w.renameTab(0, "Custom");
  REQUIRE(w.tabs()[0].toMap()["title"].toString() == "Custom");
  REQUIRE(w.activeTitle() == "Custom");
  w.renameTab(0, "");
  REQUIRE(w.tabs()[0].toMap()["title"].toString() == "My Shell Title");
}

TEST_CASE("Workspace: tab title falls back to cwd basename (OSC 7)", "[workspace]") {
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  const QString proj = dir.path() + QStringLiteral("/myproject");
  REQUIRE(QDir().mkpath(proj));
  {
    Workspace w;
    prism::pty::Profile p;
    p.shell = "/bin/sh";
    p.args = {"-c", ("printf '\\033]7;file://" + proj + "\\007'; read x").toStdString()};
    w.setDefaultProfile(p);
    w.newTab();
    REQUIRE(wait_until([&] { return w.tabs()[0].toMap()["title"].toString() == "myproject"; }));
    // Custom rename still wins over the cwd fallback.
    w.renameTab(0, "Custom");
    REQUIRE(w.tabs()[0].toMap()["title"].toString() == "Custom");
  }
  {
    // Home directory shows as "~".
    Workspace w;
    prism::pty::Profile p;
    p.shell = "/bin/sh";
    p.args = {"-c",
              ("printf '\\033]7;file://" + QDir::homePath() + "\\007'; read x").toStdString()};
    w.setDefaultProfile(p);
    w.newTab();
    REQUIRE(wait_until([&] { return w.tabs()[0].toMap()["title"].toString() == "~"; }));
  }
}

TEST_CASE("Workspace: save/restore state with layout, titles and cwd", "[workspace][restore]") {
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  const QString workdir = dir.path();

  Workspace w1;
  prism::pty::Profile p1;
  p1.shell = "/bin/sh";
  p1.args = {"-c", "printf '\\033]7;file://%s\\007' \"$PWD\"; read x"};
  p1.cwd = workdir.toStdString();
  w1.setDefaultProfile(p1);

  w1.newTab();  // session 1 at workdir
  w1.renameTab(0, "Work");
  const std::uint32_t sid2 = w1.splitFocused(true);
  REQUIRE(sid2 == 2);
  w1.setDivider(w1.dividers()[0].toMap()["nodeId"].toUInt(), 0.35);

  // Wait until both sessions reported their cwd via OSC 7.
  REQUIRE(wait_until([&] {
    return w1.sessionById(1) && !w1.sessionById(1)->cwd().isEmpty() && w1.sessionById(sid2) &&
           !w1.sessionById(sid2)->cwd().isEmpty();
  }));
  REQUIRE(w1.sessionById(1)->cwd() == workdir);

  // Second tab with one pane.
  w1.newTab();  // session 3
  REQUIRE(w1.tabCount() == 2);
  REQUIRE(w1.activeTab() == 1);

  const QJsonObject state = w1.saveState();
  REQUIRE(state.value("version").toInt() == 1);
  REQUIRE(state.value("activeTab").toInt() == 1);
  const QJsonArray tabs_json = state.value("tabs").toArray();
  REQUIRE(tabs_json.size() == 2);
  REQUIRE(tabs_json[0].toObject().value("title").toString() == "Work");
  REQUIRE(tabs_json[0].toObject().value("cwd").toObject().value("1").toString() == workdir);
  REQUIRE(tabs_json[0].toObject().value("cwd").toObject().value("2").toString() == workdir);

  // Save to file (atomic) and restore into a fresh workspace.
  const QString path = workdir + "/state/session.json";
  REQUIRE(w1.saveToFile(path));
  REQUIRE(QFile::exists(path));

  Workspace w2;
  prism::pty::Profile p2;
  p2.shell = "/bin/sh";
  p2.args = {"-c", "printf 'PWD:%s\\n' \"$PWD\"; read x"};
  w2.setDefaultProfile(p2);
  // Pre-existing state in w2 should be replaced by restore.
  w2.newTab();
  REQUIRE(w2.tabCount() == 1);

  REQUIRE(w2.restoreFromFile(path));
  REQUIRE(w2.tabCount() == 2);
  REQUIRE(w2.activeTab() == 1);
  REQUIRE(w2.tabs()[0].toMap()["title"].toString() == "Work");
  // Restored tab 1 has no reported title/cwd: shell-name fallback.
  REQUIRE(w2.tabs()[1].toMap()["title"].toString() == "sh");

  // Restored session ids are preserved.
  REQUIRE(w2.sessionById(1) != nullptr);
  REQUIRE(w2.sessionById(2) != nullptr);
  REQUIRE(w2.sessionById(3) != nullptr);
  REQUIRE(w2.activeSession() == w2.sessionById(3));

  // Check tab 0 geometry: two panes split horizontally with ratio 0.35.
  w2.setActiveTab(0);
  REQUIRE(w2.panes().size() == 2);
  REQUIRE(w2.dividers().size() == 1);
  REQUIRE(w2.dividers()[0].toMap().value("dir").toString() == "h");
  REQUIRE(w2.dividers()[0].toMap().value("ratio").toDouble() == Approx(0.35));
  REQUIRE(find_pane(w2, 1).value("w").toDouble() == Approx(0.35));
  REQUIRE(find_pane(w2, 2).value("w").toDouble() == Approx(0.65));

  // Restored panes start in the saved cwd and run the new profile.
  REQUIRE(wait_until([&] {
    return snapshot_text(w2.sessionById(1)).find("PWD:" + workdir.toStdString()) !=
           std::string::npos;
  }));
  REQUIRE(wait_until([&] {
    return snapshot_text(w2.sessionById(2)).find("PWD:" + workdir.toStdString()) !=
           std::string::npos;
  }));

  // Invalid states are rejected without disturbing the current workspace.
  const int before_tabs = w2.tabCount();
  QJsonObject bad = state;
  bad["version"] = 2;
  REQUIRE_FALSE(w2.restoreState(bad));
  REQUIRE(w2.tabCount() == before_tabs);

  QJsonObject bad_tree = state;
  QJsonArray tabs_bad = tabs_json;
  const QString single_one = QStringLiteral("{\"version\":1,\"root\":{\"session\":1}}");
  QJsonObject t0 = tabs_bad[0].toObject();
  t0["tree"] = single_one;
  tabs_bad[0] = t0;
  QJsonObject t1 = tabs_bad[1].toObject();
  t1["tree"] = single_one;
  tabs_bad[1] = t1;
  bad_tree["tabs"] = tabs_bad;
  REQUIRE_FALSE(w2.restoreState(bad_tree));  // duplicate session 1 across tabs
  REQUIRE(w2.tabCount() == before_tabs);

  QJsonObject bad_json = state;
  bad_json["tabs"] = QJsonArray{QJsonObject{{"title", "x"}, {"tree", 42}}};
  REQUIRE_FALSE(w2.restoreState(bad_json));
  REQUIRE(w2.tabCount() == before_tabs);

  QJsonObject bad_empty = state;
  std::string err;
  auto empty_tree = prism::layout::Tree::from_json("{\"version\":1,\"root\":null}", &err);
  REQUIRE(empty_tree.has_value());
  QJsonArray empty_tabs;
  empty_tabs.append(
      QJsonObject{{"title", "x"}, {"tree", QString::fromStdString(empty_tree->to_json())}});
  bad_empty["tabs"] = empty_tabs;
  REQUIRE_FALSE(w2.restoreState(bad_empty));

  // Restoring an empty tab list yields an empty workspace.
  QJsonObject empty_state;
  empty_state["version"] = 1;
  empty_state["activeTab"] = -1;
  empty_state["tabs"] = QJsonArray();
  REQUIRE(w2.restoreState(empty_state));
  REQUIRE(w2.tabCount() == 0);
  REQUIRE(w2.activeTab() == -1);

  // Restoring an empty state resets session id allocation.
  const int temp_tab = w2.newTab();
  REQUIRE(temp_tab == 0);
  REQUIRE(w2.sessionById(1) != nullptr);
}

TEST_CASE("Workspace: default state path respects XDG_STATE_HOME", "[workspace][restore]") {
  const QByteArray old = qgetenv("XDG_STATE_HOME");
  qputenv("XDG_STATE_HOME", QByteArray("/tmp/prism-state-test"));
  REQUIRE(Workspace::defaultStatePath() ==
          QStringLiteral("/tmp/prism-state-test/prism/session.json"));
  qunsetenv("XDG_STATE_HOME");
  const QString path = Workspace::defaultStatePath();
  REQUIRE(path.endsWith(QStringLiteral("/prism/session.json")));
  if (!old.isEmpty()) qputenv("XDG_STATE_HOME", old);
}

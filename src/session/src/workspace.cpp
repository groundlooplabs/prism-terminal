// SPDX-License-Identifier: MIT
#include "prism/session/workspace.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QSaveFile>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace prism::session {

namespace {

using LeafRects = std::vector<std::tuple<layout::NodeId, double, double, double, double>>;
using SplitRects = std::vector<
    std::tuple<layout::NodeId, layout::SplitDir, double, double, double, double, double>>;

void collect_layout(const layout::Tree& tree, layout::NodeId id, double x, double y, double w,
                    double h, LeafRects& leaves, SplitRects& splits) {
  if (!id) return;
  if (tree.is_leaf(id)) {
    leaves.emplace_back(id, x, y, w, h);
    return;
  }
  const layout::SplitDir dir = tree.split_dir(id);
  const double ratio = static_cast<double>(tree.ratio(id));
  splits.emplace_back(id, dir, x, y, w, h, ratio);
  const layout::NodeId a = tree.first_child(id);
  const layout::NodeId b = tree.second_child(id);
  if (dir == layout::SplitDir::Horizontal) {
    collect_layout(tree, a, x, y, w * ratio, h, leaves, splits);
    collect_layout(tree, b, x + w * ratio, y, w * (1.0 - ratio), h, leaves, splits);
  } else {
    collect_layout(tree, a, x, y, w, h * ratio, leaves, splits);
    collect_layout(tree, b, x, y + h * ratio, w, h * (1.0 - ratio), leaves, splits);
  }
}

}  // namespace

// ===========================================================================
// TabsModel
// ===========================================================================

TabsModel::TabsModel(QObject* parent) : QAbstractListModel(parent) {}

int TabsModel::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : static_cast<int>(tabs_.size());
}

QHash<int, QByteArray> TabsModel::roleNames() const {
  return {{IndexRole, "index"},   {TabIdRole, "tabId"}, {TitleRole, "title"},
          {ActiveRole, "active"}, {BellRole, "bell"},   {PaneCountRole, "paneCount"}};
}

QVariant TabsModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(tabs_.size())) {
    return {};
  }
  const QVariantMap m = tabs_[index.row()].toMap();
  switch (role) {
    case IndexRole: return m.value("index");
    case TabIdRole: return m.value("tabId");
    case TitleRole: return m.value("title");
    case ActiveRole: return m.value("active");
    case BellRole: return m.value("bell");
    case PaneCountRole: return m.value("paneCount");
    default: return {};
  }
}

void TabsModel::setTabs(QVariantList tabs) {
  auto id_of = [](const QVariant& v) { return v.toMap().value(QStringLiteral("tabId")).toUInt(); };
  std::vector<std::uint32_t> old_ids;
  std::vector<std::uint32_t> new_ids;
  for (const QVariant& v : tabs_) old_ids.push_back(id_of(v));
  for (const QVariant& v : tabs) new_ids.push_back(id_of(v));
  if (old_ids == new_ids) {
    tabs_ = std::move(tabs);
    if (!tabs_.isEmpty()) {
      emit dataChanged(index(0), index(static_cast<int>(tabs_.size()) - 1));
    }
    return;
  }

  // Remove closed tabs (reverse order keeps indices valid).
  for (int i = static_cast<int>(old_ids.size()) - 1; i >= 0; --i) {
    if (std::find(new_ids.begin(), new_ids.end(), old_ids[static_cast<std::size_t>(i)]) ==
        new_ids.end()) {
      beginRemoveRows(QModelIndex(), i, i);
      tabs_.removeAt(i);
      endRemoveRows();
    }
  }
  auto final_pos = [&](std::uint32_t id) -> int {
    for (int i = 0; i < static_cast<int>(new_ids.size()); ++i) {
      if (new_ids[static_cast<std::size_t>(i)] == id) return i;
    }
    return -1;
  };
  bool order_ok = true;
  int last_pos = -1;
  for (const QVariant& v : tabs_) {
    const int pos = final_pos(id_of(v));
    if (pos <= last_pos) {
      order_ok = false;
      break;
    }
    last_pos = pos;
  }
  if (!order_ok) {
    beginResetModel();
    tabs_ = std::move(tabs);
    endResetModel();
    return;
  }
  for (int t = 0; t < static_cast<int>(new_ids.size()); ++t) {
    const std::uint32_t id = new_ids[static_cast<std::size_t>(t)];
    bool present = false;
    for (const QVariant& v : tabs_) {
      if (id_of(v) == id) {
        present = true;
        break;
      }
    }
    if (present) continue;
    int insert_at = 0;
    for (const QVariant& v : tabs_) {
      if (final_pos(id_of(v)) < t) ++insert_at;
    }
    beginInsertRows(QModelIndex(), insert_at, insert_at);
    tabs_.insert(insert_at, tabs[t]);
    endInsertRows();
  }
  tabs_ = std::move(tabs);
  if (!tabs_.isEmpty()) {
    emit dataChanged(index(0), index(static_cast<int>(tabs_.size()) - 1));
  }
}

// ===========================================================================
// PanesModel
// ===========================================================================

PanesModel::PanesModel(QObject* parent) : QAbstractListModel(parent) {}

int PanesModel::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : static_cast<int>(panes_.size());
}

QHash<int, QByteArray> PanesModel::roleNames() const {
  return {{SessionRole, "session"},
          {SessionIdRole, "sessionId"},
          {TitleRole, "title"},
          {FocusedRole, "focused"},
          {ZoomedRole, "zoomed"},
          {XRole, "x"},
          {YRole, "y"},
          {WRole, "w"},
          {HRole, "h"},
          {PaneCountRole, "paneCount"},
          {BlockCursorRole, "blockCursor"}};
}

QVariant PanesModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(panes_.size())) {
    return {};
  }
  const QVariantMap m = panes_[index.row()].toMap();
  switch (role) {
    case SessionRole: return m.value("session");
    case SessionIdRole: return m.value("sessionId");
    case TitleRole: return m.value("title");
    case FocusedRole: return m.value("focused");
    case ZoomedRole: return m.value("zoomed");
    case XRole: return m.value("x");
    case YRole: return m.value("y");
    case WRole: return m.value("w");
    case HRole: return m.value("h");
    case PaneCountRole: return m.value("paneCount");
    case BlockCursorRole: return m.value("blockCursor");
    default: return {};
  }
}

void PanesModel::setPanes(QVariantList panes) {
  auto id_of = [](const QVariant& v) {
    return v.toMap().value(QStringLiteral("sessionId")).toUInt();
  };
  std::vector<std::uint32_t> old_ids;
  std::vector<std::uint32_t> new_ids;
  old_ids.reserve(static_cast<std::size_t>(panes_.size()));
  new_ids.reserve(static_cast<std::size_t>(panes.size()));
  for (const QVariant& v : panes_) old_ids.push_back(id_of(v));
  for (const QVariant& v : panes) new_ids.push_back(id_of(v));

  if (old_ids == new_ids) {
    panes_ = std::move(panes);
    if (!panes_.isEmpty()) {
      emit dataChanged(index(0), index(static_cast<int>(panes_.size()) - 1));
    }
    return;
  }

  // Keep existing delegates alive across splits/closes so QML can animate
  // geometry changes: remove absent panes, then insert new panes in place.
  // If the relative order of surviving panes changed, fall back to a reset.
  const std::vector<std::uint32_t> desired_order = new_ids;
  for (int i = static_cast<int>(old_ids.size()) - 1; i >= 0; --i) {
    if (std::find(desired_order.begin(), desired_order.end(),
                  old_ids[static_cast<std::size_t>(i)]) == desired_order.end()) {
      beginRemoveRows(QModelIndex(), i, i);
      panes_.removeAt(i);
      endRemoveRows();
    }
  }
  auto final_pos = [&](std::uint32_t id) -> int {
    for (int i = 0; i < static_cast<int>(desired_order.size()); ++i) {
      if (desired_order[static_cast<std::size_t>(i)] == id) return i;
    }
    return -1;
  };
  bool order_ok = true;
  int last_pos = -1;
  for (const QVariant& v : panes_) {
    const int pos = final_pos(id_of(v));
    if (pos <= last_pos) {
      order_ok = false;
      break;
    }
    last_pos = pos;
  }
  if (!order_ok) {
    beginResetModel();
    panes_ = std::move(panes);
    endResetModel();
    return;
  }

  for (int t = 0; t < static_cast<int>(new_ids.size()); ++t) {
    const std::uint32_t id = new_ids[static_cast<std::size_t>(t)];
    bool present = false;
    for (const QVariant& v : panes_) {
      if (id_of(v) == id) {
        present = true;
        break;
      }
    }
    if (present) continue;
    int insert_at = 0;
    for (const QVariant& v : panes_) {
      if (final_pos(id_of(v)) < t) ++insert_at;
    }
    beginInsertRows(QModelIndex(), insert_at, insert_at);
    panes_.insert(insert_at, panes[t]);
    endInsertRows();
  }

  // Publish all role changes (geometry, focus, title) in one dataChanged
  // sweep; surviving delegates keep their identity while bindings update.
  panes_ = std::move(panes);
  if (!panes_.isEmpty()) {
    emit dataChanged(index(0), index(static_cast<int>(panes_.size()) - 1));
  }
}

DividersModel::DividersModel(QObject* parent) : QAbstractListModel(parent) {}

int DividersModel::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : static_cast<int>(dividers_.size());
}

QHash<int, QByteArray> DividersModel::roleNames() const {
  return {{NodeIdRole, "nodeId"}, {DirRole, "dir"}, {XRole, "x"},        {YRole, "y"},
          {WRole, "w"},           {HRole, "h"},     {RatioRole, "ratio"}};
}

QVariant DividersModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(dividers_.size())) {
    return {};
  }
  const QVariantMap m = dividers_[index.row()].toMap();
  switch (role) {
    case NodeIdRole: return m.value("nodeId");
    case DirRole: return m.value("dir");
    case XRole: return m.value("x");
    case YRole: return m.value("y");
    case WRole: return m.value("w");
    case HRole: return m.value("h");
    case RatioRole: return m.value("ratio");
    default: return {};
  }
}

void DividersModel::setDividers(QVariantList dividers) {
  bool same_structure = dividers.size() == dividers_.size();
  if (same_structure) {
    for (int i = 0; i < dividers.size(); ++i) {
      if (dividers_[i].toMap().value("nodeId").toUInt() !=
          dividers[i].toMap().value("nodeId").toUInt()) {
        same_structure = false;
        break;
      }
    }
  }
  if (same_structure) {
    dividers_ = std::move(dividers);
    if (!dividers_.isEmpty()) {
      emit dataChanged(index(0), index(static_cast<int>(dividers_.size()) - 1));
    }
    return;
  }
  beginResetModel();
  dividers_ = std::move(dividers);
  endResetModel();
}

// ===========================================================================
// Workspace
// ===========================================================================

Workspace::Workspace(QObject* parent) : QObject(parent) {
  tabs_model_ = new TabsModel(this);
  panes_model_ = new PanesModel(this);
  dividers_model_ = new DividersModel(this);
  default_profile_.shell = pty::default_shell();
  default_profile_.login_shell = false;
  default_profile_.term = "xterm-256color";
  undo_timer_ = new QTimer(this);
  undo_timer_->setSingleShot(true);
  connect(undo_timer_, &QTimer::timeout, this, [this]() {
    if (pending_close_valid_) {
      finalizePendingClose();
      notifyLayoutChanged();
    }
  });
}

Workspace::~Workspace() {
  if (undo_timer_ != nullptr) undo_timer_->stop();
  pending_close_valid_ = false;
  for (auto& [id, session] : sessions_) {
    (void)id;
    if (session != nullptr) {
      session->disconnect(this);
      delete session;
    }
  }
  sessions_.clear();
}

Session* Workspace::sessionById(std::uint32_t id) const {
  const auto it = sessions_.find(id);
  return it == sessions_.end() ? nullptr : it->second;
}

Session* Workspace::activeSession() const {
  if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return nullptr;
  const Tab& tab = tabs_[static_cast<std::size_t>(active_)];
  const layout::NodeId leaf = tab.tree.focused();
  if (!leaf) return nullptr;
  return sessionById(tab.tree.session(leaf));
}

Session* Workspace::createSession(std::uint32_t id, const pty::Profile& profile) {
  auto* session = new Session(this);
  sessions_[id] = session;
  session->setShellIntegration(integration_);
  session->setTerminalSettings(terminal_settings_);
  session->start(profile, 24, 80);
  return session;
}

void Workspace::destroySession(std::uint32_t id) {
  const auto it = sessions_.find(id);
  if (it == sessions_.end()) return;
  Session* session = it->second;
  sessions_.erase(it);
  if (session != nullptr) {
    session->disconnect(this);
    delete session;
  }
}

int Workspace::tabIndexById(std::uint32_t tab_id) const {
  for (std::size_t i = 0; i < tabs_.size(); ++i) {
    if (tabs_[i].tab_id == tab_id) return static_cast<int>(i);
  }
  return -1;
}

void Workspace::hookSession(Session* session, std::uint32_t id, std::uint32_t tab_id) {
  if (session == nullptr) return;
  connect(session, &Session::bell, this, [this, tab_id]() {
    const int idx = tabIndexById(tab_id);
    if (idx < 0) return;
    if (idx != active_) {
      tabs_[static_cast<std::size_t>(idx)].bell = true;
      emit tabBell(idx);
      notifyLayoutChanged();
    }
  });
  connect(session, &Session::titleChanged, this, [this]() { notifyLayoutChanged(); });
  connect(session, &Session::cwdChanged, this, [this]() { notifyLayoutChanged(); });
  connect(session, &Session::runningChanged, this, [this]() { notifyLayoutChanged(); });
  emit sessionCreated(session);
  (void)id;
}

void Workspace::applyTerminalSettings(const TerminalSettings& settings) {
  terminal_settings_ = settings;
  for (auto& [id, session] : sessions_) {
    (void)id;
    if (session == nullptr) continue;
    session->setTerminalSettings(settings);
  }
}

void Workspace::applyShellIntegration(const ShellIntegrationSettings& settings) {
  integration_ = settings;
  for (auto& [id, session] : sessions_) {
    (void)id;
    if (session == nullptr) continue;
    session->setShellIntegration(settings);
    if (settings.theme.has_value()) {
      session->setTheme(*settings.theme, settings.theme_serial);
    }
  }
}

void Workspace::finalizePendingClose() {
  if (!pending_close_valid_) return;
  if (undo_timer_ != nullptr) undo_timer_->stop();
  const std::uint32_t session_id = pending_session_id_;
  const std::uint32_t tab_id = pending_tab_id_;
  pending_close_valid_ = false;
  pending_session_id_ = 0;
  pending_tab_id_ = 0;
  const int idx = tabIndexById(tab_id);
  if (idx >= 0) tabs_[static_cast<std::size_t>(idx)].tree.clear_undo();
  destroySession(session_id);
}

void Workspace::emitActiveIfChanged(Session* before) {
  if (activeSession() != before) emit activeSessionChanged();
}

void Workspace::notifyLayoutChanged() {
  if (tabs_model_ != nullptr) tabs_model_->setTabs(tabs());
  if (panes_model_ != nullptr) panes_model_->setPanes(panes());
  if (dividers_model_ != nullptr) dividers_model_->setDividers(dividers());
  emit layoutChanged();
}

// ---------------------------------------------------------------------------
// QML snapshots
// ---------------------------------------------------------------------------

namespace {

QString tab_display_title(const layout::Tree& tree, const std::string& custom,
                          const std::unordered_map<std::uint32_t, Session*>& sessions) {
  if (!custom.empty()) return QString::fromStdString(custom);
  const layout::NodeId leaf = tree.focused();
  if (leaf) {
    const auto it = sessions.find(tree.session(leaf));
    if (it != sessions.end() && it->second != nullptr) {
      Session* session = it->second;
      if (!session->title().isEmpty()) return session->title();
      // Fall back to the working directory (OSC 7) so tabs identify
      // themselves by project folder instead of a generic "Terminal".
      const QString cwd = session->cwd();
      if (!cwd.isEmpty()) {
        const QString dir = QDir::cleanPath(cwd);
        if (dir == QDir::homePath()) return QStringLiteral("~");
        if (dir == QStringLiteral("/")) return QStringLiteral("/");
        const QString base = QFileInfo(dir).fileName();
        if (!base.isEmpty()) return base;
      }
      // Before the first prompt (no title/cwd yet) name the tab after the
      // shell/program itself so a brand-new tab is never blank/generic.
      if (!session->shellName().isEmpty()) return session->shellName();
    }
  }
  return QStringLiteral("Terminal");
}

}  // namespace

QVariantList Workspace::tabs() const {
  QVariantList out;
  out.reserve(static_cast<qsizetype>(tabs_.size()));
  for (std::size_t i = 0; i < tabs_.size(); ++i) {
    const Tab& tab = tabs_[i];
    QVariantMap m;
    m["index"] = static_cast<int>(i);
    m["tabId"] = static_cast<uint>(tab.tab_id);
    m["title"] = tab_display_title(tab.tree, tab.custom_title, sessions_);
    m["active"] = static_cast<int>(i) == active_;
    m["bell"] = tab.bell;
    m["paneCount"] = tab.tree.leaf_count();
    out.push_back(m);
  }
  return out;
}

QVariantList Workspace::panes() const {
  QVariantList out;
  if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return out;
  const Tab& tab = tabs_[static_cast<std::size_t>(active_)];
  if (tab.tree.empty()) return out;

  LeafRects leaves;
  SplitRects splits;
  const layout::NodeId zoomed = tab.tree.zoomed();
  if (zoomed) {
    leaves.emplace_back(zoomed, 0.0, 0.0, 1.0, 1.0);
  } else {
    collect_layout(tab.tree, tab.tree.root(), 0.0, 0.0, 1.0, 1.0, leaves, splits);
  }

  for (const auto& [leaf, x, y, w, h] : leaves) {
    const std::uint32_t sid = tab.tree.session(leaf);
    Session* session = sessionById(sid);
    if (session == nullptr) continue;
    QVariantMap m;
    m["session"] = QVariant::fromValue<QObject*>(session);
    m["sessionId"] = static_cast<uint>(sid);
    m["title"] = session->title().isEmpty() ? QStringLiteral("Terminal") : session->title();
    m["focused"] = leaf == tab.tree.focused();
    m["zoomed"] = leaf == tab.tree.zoomed();
    m["x"] = x;
    m["y"] = y;
    m["w"] = w;
    m["h"] = h;
    m["paneCount"] = tab.tree.leaf_count();
    out.push_back(m);
  }
  return out;
}

QVariantList Workspace::dividers() const {
  QVariantList out;
  if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return out;
  const Tab& tab = tabs_[static_cast<std::size_t>(active_)];
  if (tab.tree.empty() || tab.tree.zoomed()) return out;
  LeafRects leaves;
  SplitRects splits;
  collect_layout(tab.tree, tab.tree.root(), 0.0, 0.0, 1.0, 1.0, leaves, splits);
  out.reserve(static_cast<qsizetype>(splits.size()));
  for (const auto& [node, dir, x, y, w, h, ratio] : splits) {
    QVariantMap m;
    m["nodeId"] = static_cast<uint>(node.value);
    m["dir"] = dir == layout::SplitDir::Horizontal ? QStringLiteral("h") : QStringLiteral("v");
    m["x"] = x;
    m["y"] = y;
    m["w"] = w;
    m["h"] = h;
    m["ratio"] = ratio;
    out.push_back(m);
  }
  return out;
}

QString Workspace::activeTitle() const {
  if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return QStringLiteral("Prism");
  const Tab& tab = tabs_[static_cast<std::size_t>(active_)];
  return tab_display_title(tab.tree, tab.custom_title, sessions_);
}

// ---------------------------------------------------------------------------
// Tab commands
// ---------------------------------------------------------------------------

int Workspace::newTab() { return addTab({}); }

int Workspace::newSerialTab(std::shared_ptr<pty::SerialPort> port) {
  if (!port) return -1;
  return addTab([port](Session* session) { session->startSerial(port, 24, 80); });
}

int Workspace::newSshTab(const SshProfile& connection, const QString& ssh_path) {
  return addTab([&](Session* session) { session->startSsh(connection, ssh_path, 24, 80); });
}

int Workspace::addTab(const std::function<void(Session*)>& start) {
  const std::uint32_t sid = next_session_id_++;
  const std::uint32_t tab_id = next_tab_id_++;
  Tab tab;
  tab.tab_id = tab_id;
  tab.tree = layout::Tree(sid);
  tabs_.push_back(std::move(tab));
  if (start) {
    auto* session = new Session(this);
    sessions_[sid] = session;
    session->setTerminalSettings(terminal_settings_);
    start(session);
  } else {
    createSession(sid, default_profile_);
  }
  hookSession(sessions_[sid], sid, tab_id);
  active_ = static_cast<int>(tabs_.size()) - 1;
  tabs_[static_cast<std::size_t>(active_)].bell = false;
  active_session_id_ = sid;
  notifyLayoutChanged();
  emit activeSessionChanged();
  return active_;
}

void Workspace::closeTab(int index) {
  if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
  const std::uint32_t tab_id = tabs_[static_cast<std::size_t>(index)].tab_id;
  if (pending_close_valid_ && pending_tab_id_ == tab_id) {
    if (undo_timer_ != nullptr) undo_timer_->stop();
    pending_close_valid_ = false;
    destroySession(pending_session_id_);
    pending_session_id_ = 0;
    pending_tab_id_ = 0;
  }
  Session* before = activeSession();
  const std::vector<layout::NodeId> leaves = tabs_[static_cast<std::size_t>(index)].tree.leaves();
  std::vector<std::uint32_t> ids;
  ids.reserve(leaves.size());
  for (const layout::NodeId leaf : leaves) {
    ids.push_back(tabs_[static_cast<std::size_t>(index)].tree.session(leaf));
  }
  tabs_.erase(tabs_.begin() + index);
  for (std::uint32_t id : ids) destroySession(id);
  if (tabs_.empty()) {
    active_ = -1;
    active_session_id_ = 0;
  } else {
    if (index < active_) {
      --active_;
    } else if (index == active_ && active_ >= static_cast<int>(tabs_.size())) {
      active_ = static_cast<int>(tabs_.size()) - 1;
    }
    if (active_ >= 0) {
      tabs_[static_cast<std::size_t>(active_)].bell = false;
      layout::Tree& tree = tabs_[static_cast<std::size_t>(active_)].tree;
      active_session_id_ = tree.session(tree.focused());
    }
  }
  notifyLayoutChanged();
  emitActiveIfChanged(before);
}

void Workspace::setActiveTab(int index) {
  if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
  Session* before = activeSession();
  active_ = index;
  tabs_[static_cast<std::size_t>(index)].bell = false;
  const layout::Tree& tree = tabs_[static_cast<std::size_t>(index)].tree;
  active_session_id_ = tree.session(tree.focused());
  notifyLayoutChanged();
  emitActiveIfChanged(before);
}

void Workspace::nextTab() {
  if (tabs_.size() < 2) return;
  setActiveTab((active_ + 1) % static_cast<int>(tabs_.size()));
}

void Workspace::prevTab() {
  if (tabs_.size() < 2) return;
  const int n = static_cast<int>(tabs_.size());
  setActiveTab((active_ - 1 + n) % n);
}

void Workspace::moveTab(int from, int to) {
  const int n = static_cast<int>(tabs_.size());
  if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
  const std::uint32_t active_tab_id =
      active_ >= 0 ? tabs_[static_cast<std::size_t>(active_)].tab_id : 0;
  Tab moved = std::move(tabs_[static_cast<std::size_t>(from)]);
  tabs_.erase(tabs_.begin() + from);
  tabs_.insert(tabs_.begin() + to, std::move(moved));
  active_ = active_tab_id == 0 ? -1 : tabIndexById(active_tab_id);
  notifyLayoutChanged();
}

void Workspace::renameTab(int index, const QString& title) {
  if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
  tabs_[static_cast<std::size_t>(index)].custom_title = title.toStdString();
  notifyLayoutChanged();
}

// ---------------------------------------------------------------------------
// Pane commands
// ---------------------------------------------------------------------------

std::uint32_t Workspace::splitPane(std::uint32_t session_id, bool horizontal) {
  int tab_index = -1;
  layout::NodeId leaf;
  for (int t = 0; t < static_cast<int>(tabs_.size()); ++t) {
    const int idx = (active_ >= 0) ? ((active_ + t) % static_cast<int>(tabs_.size())) : t;
    const layout::NodeId found =
        tabs_[static_cast<std::size_t>(idx)].tree.leaf_for_session(session_id);
    if (found) {
      tab_index = idx;
      leaf = found;
      break;
    }
  }
  if (tab_index < 0 || !leaf) return 0;

  Session* before = activeSession();
  const std::uint32_t new_id = next_session_id_;
  layout::Tree& tree = tabs_[static_cast<std::size_t>(tab_index)].tree;
  const layout::NodeId node = tree.split(
      leaf, horizontal ? layout::SplitDir::Horizontal : layout::SplitDir::Vertical, new_id);
  if (!node) return 0;
  ++next_session_id_;

  pty::Profile profile = default_profile_;
  Session* source = sessionById(session_id);
  if (source != nullptr && !source->cwd().isEmpty()) {
    profile.cwd = source->cwd().toStdString();
  }
  active_ = tab_index;
  tabs_[static_cast<std::size_t>(active_)].bell = false;
  createSession(new_id, profile);
  hookSession(sessions_[new_id], new_id, tabs_[static_cast<std::size_t>(tab_index)].tab_id);
  active_session_id_ = new_id;
  notifyLayoutChanged();
  emitActiveIfChanged(before);
  return new_id;
}

std::uint32_t Workspace::splitFocused(bool horizontal) {
  if (active_ < 0) return 0;
  const layout::Tree& tree = tabs_[static_cast<std::size_t>(active_)].tree;
  const layout::NodeId leaf = tree.focused();
  if (!leaf) return 0;
  return splitPane(tree.session(leaf), horizontal);
}

void Workspace::closePane(std::uint32_t session_id) {
  int tab_index = -1;
  layout::NodeId leaf;
  for (int t = 0; t < static_cast<int>(tabs_.size()); ++t) {
    const layout::NodeId found =
        tabs_[static_cast<std::size_t>(t)].tree.leaf_for_session(session_id);
    if (found) {
      tab_index = t;
      leaf = found;
      break;
    }
  }
  if (tab_index < 0 || !leaf) return;
  layout::Tree& tree = tabs_[static_cast<std::size_t>(tab_index)].tree;
  if (tree.leaf_count() <= 1) {
    closeTab(tab_index);
    return;
  }
  if (pending_close_valid_) finalizePendingClose();
  Session* before = activeSession();
  if (!tree.close(leaf)) return;
  pending_close_valid_ = true;
  pending_tab_id_ = tabs_[static_cast<std::size_t>(tab_index)].tab_id;
  pending_session_id_ = session_id;
  active_session_id_ = tree.session(tree.focused());
  if (undo_grace_ms_ <= 0) {
    finalizePendingClose();
  } else if (undo_timer_ != nullptr) {
    undo_timer_->start(undo_grace_ms_);
  }
  notifyLayoutChanged();
  emitActiveIfChanged(before);
}

bool Workspace::undoClosePane() {
  if (!pending_close_valid_) return false;
  const int idx = tabIndexById(pending_tab_id_);
  if (idx < 0) {
    finalizePendingClose();
    notifyLayoutChanged();
    return false;
  }
  if (undo_timer_ != nullptr) undo_timer_->stop();
  Session* before = activeSession();
  const layout::NodeId restored = tabs_[static_cast<std::size_t>(idx)].tree.undo_close();
  pending_close_valid_ = false;
  pending_tab_id_ = 0;
  pending_session_id_ = 0;
  active_ = idx;
  tabs_[static_cast<std::size_t>(idx)].bell = false;
  const layout::Tree& tree = tabs_[static_cast<std::size_t>(idx)].tree;
  active_session_id_ = tree.session(tree.focused());
  notifyLayoutChanged();
  emitActiveIfChanged(before);
  return restored.value != 0 || !tabs_[static_cast<std::size_t>(idx)].tree.empty();
}

void Workspace::focusPane(std::uint32_t session_id) {
  for (int t = 0; t < static_cast<int>(tabs_.size()); ++t) {
    layout::Tree& tree = tabs_[static_cast<std::size_t>(t)].tree;
    const layout::NodeId leaf = tree.leaf_for_session(session_id);
    if (!leaf) continue;
    if (t == active_ && tree.focused() == leaf) return;
    Session* before = activeSession();
    if (!tree.focus(leaf)) return;
    active_ = t;
    tabs_[static_cast<std::size_t>(t)].bell = false;
    active_session_id_ = session_id;
    notifyLayoutChanged();
    emitActiveIfChanged(before);
    return;
  }
}

void Workspace::focusDirection(int direction) {
  if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return;
  if (direction < 0 || direction > 3) return;
  Session* before = activeSession();
  layout::Tree& tree = tabs_[static_cast<std::size_t>(active_)].tree;
  const bool moved = tree.move_focus(static_cast<layout::Direction>(direction));
  if (!moved) return;
  active_session_id_ = tree.session(tree.focused());
  notifyLayoutChanged();
  emitActiveIfChanged(before);
}

void Workspace::focusNextPane() {
  if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return;
  layout::Tree& tree = tabs_[static_cast<std::size_t>(active_)].tree;
  const std::vector<layout::NodeId> leaves = tree.leaves();
  if (leaves.size() <= 1) return;
  std::size_t current = 0;
  for (std::size_t i = 0; i < leaves.size(); ++i) {
    if (leaves[i] == tree.focused()) current = i;
  }
  const layout::NodeId next = leaves[(current + 1) % leaves.size()];
  Session* before = activeSession();
  (void)tree.focus(next);
  if (tree.zoomed()) tree.zoom(next);
  active_session_id_ = tree.session(next);
  notifyLayoutChanged();
  emitActiveIfChanged(before);
}

void Workspace::zoomPane(std::uint32_t session_id) {
  for (int t = 0; t < static_cast<int>(tabs_.size()); ++t) {
    layout::Tree& tree = tabs_[static_cast<std::size_t>(t)].tree;
    const layout::NodeId leaf = tree.leaf_for_session(session_id);
    if (!leaf) continue;
    Session* before = activeSession();
    active_ = t;
    tabs_[static_cast<std::size_t>(t)].bell = false;
    tree.zoom(leaf);
    active_session_id_ = tree.session(tree.focused());
    notifyLayoutChanged();
    emitActiveIfChanged(before);
    return;
  }
}

void Workspace::setDivider(std::uint32_t node_id, double ratio) {
  if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return;
  if (!std::isfinite(ratio)) return;
  layout::Tree& tree = tabs_[static_cast<std::size_t>(active_)].tree;
  if (tree.set_ratio(layout::NodeId{node_id}, static_cast<float>(ratio))) {
    notifyLayoutChanged();
  }
}

// ---------------------------------------------------------------------------
// Detach / adopt (T3.5)
// ---------------------------------------------------------------------------

std::optional<TabHandle> Workspace::takeTab(int index) {
  if (index < 0 || index >= static_cast<int>(tabs_.size())) return std::nullopt;
  const std::uint32_t tab_id = tabs_[static_cast<std::size_t>(index)].tab_id;
  if (pending_close_valid_ && pending_tab_id_ == tab_id) {
    finalizePendingClose();
  }
  Session* before = activeSession();
  TabHandle handle;
  handle.custom_title = tabs_[static_cast<std::size_t>(index)].custom_title;
  handle.tree = std::move(tabs_[static_cast<std::size_t>(index)].tree);
  for (const layout::NodeId leaf : handle.tree.leaves()) {
    const std::uint32_t sid = handle.tree.session(leaf);
    const auto it = sessions_.find(sid);
    if (it == sessions_.end() || it->second == nullptr) continue;
    Session* session = it->second;
    session->disconnect(this);
    // Reparent to nullptr for the transfer; adoptTab() reparents it.
    session->setParent(nullptr);
    handle.sessions.emplace_back(sid, session);
    sessions_.erase(it);
  }
  tabs_.erase(tabs_.begin() + index);
  if (tabs_.empty()) {
    active_ = -1;
    active_session_id_ = 0;
  } else {
    if (index < active_) --active_;
    else if (index == active_ && active_ >= static_cast<int>(tabs_.size())) {
      active_ = static_cast<int>(tabs_.size()) - 1;
    }
    if (active_ >= 0) {
      tabs_[static_cast<std::size_t>(active_)].bell = false;
      const layout::Tree& tree = tabs_[static_cast<std::size_t>(active_)].tree;
      active_session_id_ = tree.session(tree.focused());
    }
  }
  notifyLayoutChanged();
  emitActiveIfChanged(before);
  return handle;
}

bool Workspace::adoptTab(TabHandle&& handle) {
  if (handle.tree.empty()) return false;
  for (const auto& [sid, session] : handle.sessions) {
    if (session == nullptr || sessions_.count(sid) != 0) return false;
  }
  const std::uint32_t tab_id = next_tab_id_++;
  Tab tab;
  tab.tab_id = tab_id;
  tab.custom_title = handle.custom_title;
  tab.tree = std::move(handle.tree);
  tabs_.push_back(std::move(tab));
  for (auto& [sid, session] : handle.sessions) {
    session->setParent(this);
    session->setTerminalSettings(terminal_settings_);
    if (integration_.theme.has_value())
      session->setTheme(*integration_.theme, integration_.theme_serial);
    sessions_[sid] = session;
    next_session_id_ = std::max(next_session_id_, sid + 1);
    hookSession(session, sid, tab_id);
  }
  handle.sessions.clear();
  Session* before = activeSession();
  active_ = static_cast<int>(tabs_.size()) - 1;
  tabs_[static_cast<std::size_t>(active_)].bell = false;
  const layout::Tree& tree = tabs_[static_cast<std::size_t>(active_)].tree;
  active_session_id_ = tree.session(tree.focused());
  notifyLayoutChanged();
  emitActiveIfChanged(before);
  return true;
}

// ---------------------------------------------------------------------------
// State save/restore (T3.4)
// ---------------------------------------------------------------------------

QJsonObject Workspace::saveState() const {
  QJsonObject root;
  root["version"] = 1;
  int active = active_;
  QJsonArray tabs_arr;
  for (std::size_t i = 0; i < tabs_.size(); ++i) {
    const Tab& tab = tabs_[i];
    // Serial and ssh connections are not reopened at launch, and nothing about
    // them belongs on disk: leave their panes out (a copy of the tree is
    // pruned) and skip tabs that had nothing else.
    auto tree = layout::Tree::from_json(tab.tree.to_json(), nullptr);
    if (!tree) continue;
    for (const layout::NodeId leaf : tab.tree.leaves()) {
      const Session* session = sessionById(tab.tree.session(leaf));
      if (session == nullptr || !(session->isSerial() || session->isSsh())) continue;
      tree->close_permanent(tree->leaf_for_session(tab.tree.session(leaf)));
    }
    if (tree->empty()) {
      if (static_cast<int>(i) < active_) --active;
      continue;
    }
    QJsonObject t;
    t["title"] = QString::fromStdString(tab.custom_title);
    t["tree"] = QString::fromStdString(tree->to_json());
    QJsonObject cwds;
    for (const layout::NodeId leaf : tree->leaves()) {
      const std::uint32_t sid = tree->session(leaf);
      const Session* session = sessionById(sid);
      if (session != nullptr && !session->cwd().isEmpty()) {
        cwds[QString::number(sid)] = session->cwd();
      }
    }
    t["cwd"] = cwds;
    tabs_arr.append(t);
  }
  root["tabs"] = tabs_arr;
  root["activeTab"] = std::min(active, static_cast<int>(tabs_arr.size()) - 1);
  return root;
}

bool Workspace::restoreState(const QJsonObject& state) {
  const QJsonValue version = state.value("version");
  if (!version.isDouble() || version.toInt() != 1) return false;
  const QJsonValue tabs_val = state.value("tabs");
  if (!tabs_val.isArray()) return false;

  struct ParsedTab {
    std::string title;
    layout::Tree tree;
    std::map<std::uint32_t, QString> cwds;
  };
  std::vector<ParsedTab> parsed;
  std::set<std::uint32_t> used_sessions;
  std::uint32_t max_session = 0;

  for (const QJsonValue& tv : tabs_val.toArray()) {
    if (!tv.isObject()) return false;
    const QJsonObject to = tv.toObject();
    const QJsonValue tree_val = to.value("tree");
    if (!tree_val.isString()) return false;
    std::string err;
    auto tree = layout::Tree::from_json(tree_val.toString().toStdString(), &err);
    if (!tree) return false;
    if (tree->empty()) return false;
    ParsedTab pt;
    pt.title = to.value("title").toString().toStdString();
    pt.tree = std::move(*tree);
    const QJsonValue cwds_val = to.value("cwd");
    if (cwds_val.isObject()) {
      const QJsonObject cwds = cwds_val.toObject();
      for (const layout::NodeId leaf : pt.tree.leaves()) {
        const std::uint32_t sid = pt.tree.session(leaf);
        if (!used_sessions.insert(sid).second) return false;  // duplicate session id
        max_session = std::max(max_session, sid);
        const auto it = cwds.find(QString::number(sid));
        if (it != cwds.end() && it->isString() && !it->toString().isEmpty()) {
          pt.cwds[sid] = it->toString();
        }
      }
    } else {
      for (const layout::NodeId leaf : pt.tree.leaves()) {
        const std::uint32_t sid = pt.tree.session(leaf);
        if (!used_sessions.insert(sid).second) return false;
        max_session = std::max(max_session, sid);
      }
    }
    parsed.push_back(std::move(pt));
  }

  int active_tab = state.value("activeTab").toInt(-1);
  if (parsed.empty()) active_tab = -1;
  else if (active_tab < 0 || active_tab >= static_cast<int>(parsed.size())) {
    active_tab = 0;
  }

  // Validation complete: tear down current sessions and commit the new state.
  if (undo_timer_ != nullptr) undo_timer_->stop();
  pending_close_valid_ = false;
  pending_tab_id_ = 0;
  pending_session_id_ = 0;
  for (auto& [id, session] : sessions_) {
    (void)id;
    if (session != nullptr) {
      session->disconnect(this);
      delete session;
    }
  }
  sessions_.clear();
  tabs_.clear();
  active_ = -1;
  active_session_id_ = 0;
  next_session_id_ = max_session + 1;

  for (auto& pt : parsed) {
    const std::uint32_t tab_id = next_tab_id_++;
    const std::uint32_t first_sid = pt.tree.session(pt.tree.leaves().front());
    Tab tab;
    tab.tab_id = tab_id;
    tab.custom_title = pt.title;
    tab.tree = std::move(pt.tree);
    tabs_.push_back(std::move(tab));
    // Create sessions for every leaf of this tab.
    for (const layout::NodeId leaf : tabs_.back().tree.leaves()) {
      const std::uint32_t sid = tabs_.back().tree.session(leaf);
      pty::Profile profile = default_profile_;
      const auto cwd_it = pt.cwds.find(sid);
      if (cwd_it != pt.cwds.end()) profile.cwd = cwd_it->second.toStdString();
      createSession(sid, profile);
      hookSession(sessions_[sid], sid, tab_id);
    }
    (void)first_sid;
  }
  active_ = active_tab;
  if (active_ >= 0) {
    tabs_[static_cast<std::size_t>(active_)].bell = false;
    const layout::Tree& tree = tabs_[static_cast<std::size_t>(active_)].tree;
    active_session_id_ = tree.session(tree.focused());
  }
  notifyLayoutChanged();
  emit activeSessionChanged();
  return true;
}

bool Workspace::saveToFile(const QString& path) const {
  const QFileInfo info(path);
  QDir().mkpath(info.absolutePath());
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
  const QByteArray data = QJsonDocument(saveState()).toJson(QJsonDocument::Indented);
  if (file.write(data) != data.size()) {
    file.cancelWriting();
    return false;
  }
  return file.commit();
}

bool Workspace::restoreFromFile(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return false;
  const QByteArray data = file.readAll();
  QJsonParseError err{};
  const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
  if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
  return restoreState(doc.object());
}

QString Workspace::defaultStatePath() {
  QString base = qEnvironmentVariable("XDG_STATE_HOME");
  if (base.isEmpty()) {
    base = QDir::homePath() + QStringLiteral("/.local/state");
  }
  return base + QStringLiteral("/prism/session.json");
}

}  // namespace prism::session

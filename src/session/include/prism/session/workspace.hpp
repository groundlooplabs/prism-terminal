// SPDX-License-Identifier: MIT
// Prism session — tabs + tiled panes workspace model (PLAN.md M3).
//
// A Workspace owns a list of tabs; each tab is a layout::Tree whose leaves map
// to Session objects owned by the workspace. It exposes a flat, QML-friendly
// description of the active tab's panes and dividers (normalized rectangles)
// and implements tab/pane commands, pane-close undo grace period, and JSON
// state save/restore (including per-pane cwd).
#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QVariantList>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "prism/layout/tree.hpp"
#include "prism/pty/process.hpp"
#include "prism/session/session.hpp"

class QTimer;

namespace prism::session {

/// List model over the active tab's visible panes (stable rows across focus /
/// geometry changes; reset on tab switch, split, close or zoom changes).
/// List model over Workspace tabs with stable identities so QML tab
/// delegates survive tab open/close/activation and can animate transitions.
class TabsModel : public QAbstractListModel {
  Q_OBJECT
 public:
  enum Role {
    IndexRole = Qt::UserRole + 1,
    TabIdRole,
    TitleRole,
    ActiveRole,
    BellRole,
    PaneCountRole,
  };
  explicit TabsModel(QObject* parent = nullptr);
  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;
  QVariantList tabs() const { return tabs_; }
  void setTabs(QVariantList tabs);

 private:
  QVariantList tabs_;
};

class PanesModel : public QAbstractListModel {
  Q_OBJECT
 public:
  enum Role {
    SessionRole = Qt::UserRole + 1,
    SessionIdRole,
    TitleRole,
    FocusedRole,
    ZoomedRole,
    XRole,
    YRole,
    WRole,
    HRole,
    PaneCountRole,
    BlockCursorRole,
  };
  explicit PanesModel(QObject* parent = nullptr);
  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;
  QVariantList panes() const { return panes_; }
  void setPanes(QVariantList panes);

 private:
  QVariantList panes_;
};

/// List model over the active tab's split dividers (stable rows while only
/// ratios/geometry change).
class DividersModel : public QAbstractListModel {
  Q_OBJECT
 public:
  enum Role {
    NodeIdRole = Qt::UserRole + 1,
    DirRole,
    XRole,
    YRole,
    WRole,
    HRole,
    RatioRole,
  };
  explicit DividersModel(QObject* parent = nullptr);
  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;
  QVariantList dividers() const { return dividers_; }
  void setDividers(QVariantList dividers);

 private:
  QVariantList dividers_;
};

/// A tab detached from one workspace so it can be adopted by another (T3.5).
struct TabHandle {
  std::string custom_title;
  layout::Tree tree;
  std::vector<std::pair<std::uint32_t, Session*>> sessions;
};

class Workspace : public QObject {
  Q_OBJECT
  Q_PROPERTY(int activeTab READ activeTab NOTIFY layoutChanged)
  Q_PROPERTY(int tabCount READ tabCount NOTIFY layoutChanged)
  Q_PROPERTY(QVariantList tabs READ tabs NOTIFY layoutChanged)
  Q_PROPERTY(QVariantList panes READ panes NOTIFY layoutChanged)
  Q_PROPERTY(QVariantList dividers READ dividers NOTIFY layoutChanged)
  Q_PROPERTY(QString activeTitle READ activeTitle NOTIFY layoutChanged)
  Q_PROPERTY(bool canUndoClosePane READ canUndoClosePane NOTIFY layoutChanged)
  Q_PROPERTY(prism::session::TabsModel* tabsModel READ tabsModel CONSTANT)
  Q_PROPERTY(prism::session::PanesModel* panesModel READ panesModel CONSTANT)
  Q_PROPERTY(prism::session::DividersModel* dividersModel READ dividersModel CONSTANT)
  Q_PROPERTY(prism::session::Session* activeSession READ activeSession NOTIFY activeSessionChanged)

 public:
  explicit Workspace(QObject* parent = nullptr);
  ~Workspace() override;

  /// Profile used as the template when creating sessions (new tab/pane).
  void setDefaultProfile(const pty::Profile& profile) { default_profile_ = profile; }
  pty::Profile defaultProfile() const { return default_profile_; }
  /// Shell integration / theme settings applied to every session created by
  /// this workspace (including restored sessions and detached/adopted tabs).
  void setShellIntegration(const ShellIntegrationSettings& settings) { integration_ = settings; }
  const ShellIntegrationSettings& shellIntegration() const { return integration_; }
  /// Update integration/theme settings and push live theme updates to all
  /// existing sessions (their next prompt re-sources the theme file).
  void applyShellIntegration(const ShellIntegrationSettings& settings);
  /// Terminal behavior settings (scrollback/cursor) applied to every session
  /// in this workspace, including sessions created/restored afterwards.
  void setTerminalSettings(const TerminalSettings& settings) { terminal_settings_ = settings; }
  void applyTerminalSettings(const TerminalSettings& settings);
  TerminalSettings terminalSettings() const { return terminal_settings_; }
  /// Grace period for undo of pane close (default 5000 ms; tests may shorten).
  void setUndoGraceMs(int ms) { undo_grace_ms_ = ms; }

  int activeTab() const { return active_; }
  int tabCount() const { return static_cast<int>(tabs_.size()); }
  Session* activeSession() const;
  std::uint32_t activeSessionId() const { return active_session_id_; }
  Session* sessionById(std::uint32_t id) const;
  bool canUndoClosePane() const { return pending_close_valid_; }
  TabsModel* tabsModel() const { return tabs_model_; }
  PanesModel* panesModel() const { return panes_model_; }
  DividersModel* dividersModel() const { return dividers_model_; }

  // QML-friendly snapshots of the active tab.
  QVariantList tabs() const;
  QVariantList panes() const;
  QVariantList dividers() const;
  QString activeTitle() const;

  // ----------------------------------------------------------- tab commands
  /// Create a new tab with a fresh session and activate it. Returns its index.
  Q_INVOKABLE int newTab();
  /// Open a tab on an already connected serial port and activate it.
  int newSerialTab(std::shared_ptr<pty::SerialPort> port);
  /// Open a tab running ssh for `connection` and activate it.
  int newSshTab(const SshProfile& connection, const QString& ssh_path);
  Q_INVOKABLE void closeTab(int index);
  Q_INVOKABLE void setActiveTab(int index);
  Q_INVOKABLE void nextTab();
  Q_INVOKABLE void prevTab();
  Q_INVOKABLE void moveTab(int from, int to);
  Q_INVOKABLE void renameTab(int index, const QString& title);

  // ---------------------------------------------------------- pane commands
  /// Split the pane showing `session_id`; the new pane becomes focused and
  /// active. `horizontal` = true splits left/right, false splits top/bottom.
  /// Returns the new session id, or 0 on failure.
  Q_INVOKABLE std::uint32_t splitPane(std::uint32_t session_id, bool horizontal);
  Q_INVOKABLE std::uint32_t splitFocused(bool horizontal);
  /// Close a pane. Closing the last pane of a tab closes the tab. For
  /// multi-pane tabs the close is undoable during the grace period.
  Q_INVOKABLE void closePane(std::uint32_t session_id);
  Q_INVOKABLE bool undoClosePane();
  Q_INVOKABLE void focusPane(std::uint32_t session_id);
  /// direction: 0 = left, 1 = right, 2 = up, 3 = down.
  Q_INVOKABLE void focusDirection(int direction);
  Q_INVOKABLE void focusNextPane();
  Q_INVOKABLE void zoomPane(std::uint32_t session_id);
  Q_INVOKABLE void setDivider(std::uint32_t node_id, double ratio);

  // ----------------------------------------------- detach/adopt between windows
  /// Remove tab `index` without destroying its sessions; returns a handle that
  /// can be passed to adoptTab() on another (empty or non-conflicting)
  /// workspace. Returns nullopt for an invalid index.
  std::optional<TabHandle> takeTab(int index);
  /// Add a previously detached tab. Fails if any session id already exists in
  /// this workspace (e.g. when adopting into a non-empty workspace).
  bool adoptTab(TabHandle&& handle);

  // -------------------------------------------------------- state save/restore
  QJsonObject saveState() const;
  bool restoreState(const QJsonObject& state);
  bool saveToFile(const QString& path) const;
  bool restoreFromFile(const QString& path);
  /// $XDG_STATE_HOME/prism/session.json (or ~/.local/state/prism/session.json).
  static QString defaultStatePath();

 signals:
  void layoutChanged();
  void activeSessionChanged();
  void tabBell(int index);
  void sessionCreated(prism::session::Session* session);

 private:
  struct Tab {
    std::uint32_t tab_id = 0;
    std::string custom_title;
    layout::Tree tree;
    bool bell = false;
  };

  Session* createSession(std::uint32_t id, const pty::Profile& profile);
  /// `start` launches the new session; empty means the default shell.
  int addTab(const std::function<void(Session*)>& start);
  void destroySession(std::uint32_t id);
  void hookSession(Session* session, std::uint32_t id, std::uint32_t tab_id);
  int tabIndexById(std::uint32_t tab_id) const;
  void finalizePendingClose();
  void emitActiveIfChanged(Session* before);
  void notifyLayoutChanged();

  std::vector<Tab> tabs_;
  int active_ = -1;
  std::uint32_t next_tab_id_ = 1;
  std::uint32_t next_session_id_ = 1;
  std::unordered_map<std::uint32_t, Session*> sessions_;
  pty::Profile default_profile_;
  ShellIntegrationSettings integration_;
  TerminalSettings terminal_settings_;
  TabsModel* tabs_model_ = nullptr;
  PanesModel* panes_model_ = nullptr;
  DividersModel* dividers_model_ = nullptr;
  QTimer* undo_timer_ = nullptr;
  int undo_grace_ms_ = 5000;
  bool pending_close_valid_ = false;
  std::uint32_t pending_tab_id_ = 0;
  std::uint32_t pending_session_id_ = 0;
  std::uint32_t active_session_id_ = 0;
};

}  // namespace prism::session

// SPDX-License-Identifier: MIT
// Prism render — QQuickItem terminal view (PLAN.md T2.3-T2.6).
//
// Renders a session::Snapshot using custom scene-graph geometry: solid quads
// for cell backgrounds/selection/cursor/decorations (QSGVertexColorMaterial)
// and textured quads for glyphs from a tinted glyph atlas
// (QSGTextureMaterial). One 8-bit alpha glyph atlas is rasterized by
// FreeType/HarfBuzz on a worker/font engine and tinted per colour into the
// render atlas; never uses QML Text items for the terminal grid.
#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QQuickItem>
#include <QString>
#include <QVariantList>

#include <memory>

#include "prism/session/session.hpp"

class QTimer;
class QSGTexture;
class QSGNode;

namespace prism::render {

class FontEngine;
class TintedAtlas;

class TerminalView : public QQuickItem {
  Q_OBJECT
  Q_PROPERTY(prism::session::Session* session READ session WRITE setSession NOTIFY sessionChanged)
  Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontChanged)
  Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY fontChanged)
  Q_PROPERTY(bool ligatures READ ligatures WRITE setLigatures NOTIFY fontChanged)
  Q_PROPERTY(qreal lineHeight READ lineHeight WRITE setLineHeight NOTIFY fontChanged)
  Q_PROPERTY(qreal padding READ padding WRITE setPadding NOTIFY paddingChanged)
  Q_PROPERTY(bool smoothScroll READ smoothScroll WRITE setSmoothScroll NOTIFY smoothScrollChanged)
  Q_PROPERTY(QColor foreground READ foreground WRITE setForeground NOTIFY colorsChanged)
  Q_PROPERTY(QColor background READ background WRITE setBackground NOTIFY colorsChanged)
  Q_PROPERTY(QColor cursorColor READ cursorColor WRITE setCursorColor NOTIFY colorsChanged)
  Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor NOTIFY colorsChanged)
  Q_PROPERTY(QColor preeditColor READ preeditColor WRITE setPreeditColor NOTIFY colorsChanged)
  Q_PROPERTY(QVariantList ansiPalette READ ansiPalette WRITE setAnsiPalette NOTIFY colorsChanged)
  Q_PROPERTY(bool confirmMultilinePaste READ confirmMultilinePaste WRITE setConfirmMultilinePaste
                 NOTIFY confirmMultilinePasteChanged)
  Q_PROPERTY(bool copyOnSelect READ copyOnSelect WRITE setCopyOnSelect NOTIFY copyOnSelectChanged)
  Q_PROPERTY(int rows READ rows NOTIFY gridSizeChanged)
  Q_PROPERTY(int cols READ cols NOTIFY gridSizeChanged)
  Q_PROPERTY(int scrollbackLines READ scrollbackLines NOTIFY scrollPositionChanged)
  Q_PROPERTY(int scrollOffset READ scrollOffset NOTIFY scrollPositionChanged)
  Q_PROPERTY(bool scrollbackActive READ scrollbackActive NOTIFY scrollPositionChanged)
  Q_PROPERTY(QString preeditText READ preeditText NOTIFY preeditChanged)
  Q_PROPERTY(bool hasPendingPaste READ hasPendingPaste NOTIFY pendingPasteChanged)

 public:
  explicit TerminalView(QQuickItem* parent = nullptr);
  ~TerminalView() override;

  session::Session* session() const;
  void setSession(session::Session* session);

  QString fontFamily() const { return font_family_; }
  void setFontFamily(const QString& family);
  qreal fontSize() const { return font_size_; }
  void setFontSize(qreal size);
  bool ligatures() const { return ligatures_; }
  void setLigatures(bool enabled);
  qreal lineHeight() const { return line_height_; }
  void setLineHeight(qreal scale);
  qreal padding() const { return padding_; }
  void setPadding(qreal padding);
  bool smoothScroll() const { return smooth_scroll_; }
  void setSmoothScroll(bool enabled);

  QColor foreground() const { return foreground_; }
  void setForeground(const QColor& color);
  QColor background() const { return background_; }
  void setBackground(const QColor& color);
  QColor cursorColor() const { return cursor_color_; }
  void setCursorColor(const QColor& color);
  QColor selectionColor() const { return selection_color_; }
  void setSelectionColor(const QColor& color);
  QColor preeditColor() const { return preedit_color_; }
  void setPreeditColor(const QColor& color);
  QVariantList ansiPalette() const;
  void setAnsiPalette(const QVariantList& palette);

  bool confirmMultilinePaste() const { return confirm_multiline_paste_; }
  void setConfirmMultilinePaste(bool enabled);

  /// `terminal.copy_on_select`: copy the selection to the clipboard as soon
  /// as a drag/double-click selection is completed.
  bool copyOnSelect() const { return copy_on_select_; }
  void setCopyOnSelect(bool enabled);

  int rows() const { return rows_; }
  int cols() const { return cols_; }
  /// Scrollback size / viewport offset (0 = live bottom) from the latest
  /// snapshot; used by Pane's scrollbar. Inactive on the alternate screen.
  int scrollbackLines() const { return scrollback_lines_; }
  int scrollOffset() const { return scroll_offset_; }
  bool scrollbackActive() const { return scrollback_active_; }
  QString preeditText() const { return preedit_text_; }
  bool hasPendingPaste() const { return has_pending_paste_; }

  /// Logical size of one character cell (after DPI scaling).
  Q_INVOKABLE qreal cellWidth() const;
  Q_INVOKABLE qreal cellHeight() const;
  /// Top-left corner of the cell at (row, col) in item coordinates.
  Q_INVOKABLE QPointF cellPosition(int row, int col) const;
  /// Cell under an item-space position (clamped to the grid).
  Q_INVOKABLE QPoint cellAt(const QPointF& pos) const;

  Q_INVOKABLE void copySelection();
  /// Copy the last command's output (OSC 133 C..D marks) to the clipboard.
  Q_INVOKABLE void copyLastOutput();
  Q_INVOKABLE void clearSelection();
  /// Paste from the system clipboard (Ctrl+Shift+V / Shift+Insert).
  Q_INVOKABLE void pasteFromClipboard();
  /// Paste text honoring bracketed paste and multi-line confirmation.
  Q_INVOKABLE void pasteText(const QString& text);
  /// Confirm bypassing the multi-line paste prompt.
  Q_INVOKABLE void pasteTextConfirmed(const QString& text);
  Q_INVOKABLE void acceptPendingPaste();
  Q_INVOKABLE void rejectPendingPaste();
  Q_INVOKABLE void scrollBy(int lines);
  /// Jump to the previous (< 0) or next (> 0) OSC 133 prompt mark.
  Q_INVOKABLE void jumpToPrompt(int direction);
  Q_INVOKABLE void search(const QString& pattern, bool regex = false, bool case_sensitive = false);
  Q_INVOKABLE void searchNext();
  Q_INVOKABLE void searchPrevious();
  Q_INVOKABLE void clearSearch();
  Q_INVOKABLE void selectWordAt(int row, int col);
  Q_INVOKABLE void selectLineAt(int row, int col);
  /// mode: 0=Char, 1=Word, 2=Line, 3=Block; rows are view rows.
  Q_INVOKABLE void selectRange(int mode, int anchor_row, int anchor_col, int extent_row,
                               int extent_col);
  /// Give keyboard focus to this item.
  Q_INVOKABLE void focusTerminal();

 signals:
  void sessionChanged();
  void fontChanged();
  void paddingChanged();
  void smoothScrollChanged();
  void colorsChanged();
  void gridSizeChanged();
  void scrollPositionChanged();
  void confirmMultilinePasteChanged();
  void copyOnSelectChanged();
  void preeditChanged();
  void pendingPasteChanged();
  /// Emitted when pasted text contains newlines and confirmMultilinePaste is
  /// true; the UI shows a confirmation dialog and calls acceptPendingPaste()
  /// or rejectPendingPaste().
  void multiLinePasteRequested(const QString& text);
  /// Emitted when the link under the pointer changes: an OSC 8 hyperlink or a
  /// plain http(s) URL (empty when leaving a link). Ctrl+click opens it.
  void linkHovered(const QString& uri);
  /// Emitted when a command has been copied (for toast feedback).
  void copied(const QString& text);

 protected:
  QSGNode* updatePaintNode(QSGNode* old_node, UpdatePaintNodeData* data) override;
  void releaseResources() override;
  void geometryChange(const QRectF& new_geometry, const QRectF& old_geometry) override;

  void keyPressEvent(QKeyEvent* event) override;
  void inputMethodEvent(QInputMethodEvent* event) override;
  QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void hoverMoveEvent(QHoverEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void focusInEvent(QFocusEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;

 private slots:
  void onSnapshotReady();
  void onCursorBlinkTimeout();
  void onWindowChanged(QQuickWindow* window);

 private:
  void rebuildFont();
  void updateGridSize();
  void smoothScrollBy(int lines);
  void updateBlinkTimer();
  void resetBlink();
  /// Openable link at a view cell ({col, row}), or empty.
  QString linkAt(const QPoint& cell) const;
  void sendKeyToSession(const QKeyEvent* event);

  QPointer<session::Session> session_;
  std::shared_ptr<const session::Snapshot> snapshot_;

  QString font_family_ = QStringLiteral("monospace");
  qreal font_size_ = 14.0;
  bool ligatures_ = true;
  qreal line_height_ = 1.0;
  qreal padding_ = 2.0;
  bool smooth_scroll_ = true;
  QTimer* smooth_scroll_timer_ = nullptr;
  int smooth_scroll_remaining_ = 0;
  /// Fraction of a wheel step not yet applied, per axis.
  QPointF wheel_remainder_;

  QColor foreground_{0xe5, 0xe5, 0xe5};
  QColor background_{0x12, 0x12, 0x16};
  QColor cursor_color_{0xff, 0xff, 0xff};
  QColor selection_color_{0x3a, 0x4a, 0x6a, 0xb0};
  QColor preedit_color_{0xff, 0xd7, 0x66};
  QVariantList palette_prop_;
  bool confirm_multiline_paste_ = true;
  bool copy_on_select_ = false;

  int rows_ = 0;
  int cols_ = 0;
  int scrollback_lines_ = 0;
  int scroll_offset_ = 0;
  bool scrollback_active_ = false;
  qreal engine_dpr_ = 1.0;
  std::unique_ptr<FontEngine> font_;
  std::unique_ptr<TintedAtlas> tinted_;  // pimpl-ish render helper (owned here)
  struct RenderState;
  std::unique_ptr<RenderState> render_state_;

  QString preedit_text_;
  int preedit_cursor_ = 0;
  bool has_pending_paste_ = false;
  QString pending_paste_;

  QTimer* blink_timer_ = nullptr;
  bool cursor_blink_on_ = true;

  // Selection drag state (view rows converted to absolute line ids).
  bool dragging_ = false;
  bool drag_moved_ = false;
  session::SelectionMode drag_mode_ = session::SelectionMode::Char;
  std::uint64_t drag_anchor_line_ = 0;
  int drag_anchor_col_ = 0;
  int click_count_ = 0;
  QPoint last_click_cell_{-1, -1};
  QElapsedTimer click_timer_;
  Qt::MouseButton pressed_button_ = Qt::NoButton;
  int hover_row_ = -1;
  int hover_col_ = -1;
  QString hovered_url_;
  /// Link under an in-progress Ctrl+press; opened if released on it.
  QString pressed_link_;
};

/// Register Prism QML types (Prism 1.0: Session, TerminalView).
void registerQmlTypes();

}  // namespace prism::render

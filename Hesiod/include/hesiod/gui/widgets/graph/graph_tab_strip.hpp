/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#pragma once
#include <functional>
#include <memory>
#include <vector>

#include <QPainterPath>
#include <QStringList>
#include <QTransform>
#include <QWidget>

#include "hesiod/gui/motion/motion.hpp"

namespace hesiod
{

// =====================================
// GraphTabStrip
// =====================================

// The graphs of a project as tabs along an edge of the node editor, in the
// manner of browser tabs: the current one is part of the editor (same
// background, its outline flowing into the editor's border through concave
// feet), the others sit back quietly and lift on hover. Switching animates the
// tabs rising and settling. A trailing "+" asks for a new graph.
//
// Laid out in "strip space" (x along the edge, y across it, y growing towards
// the editor); a vertical strip is the same drawing with x and y swapped, its
// labels turned to read top to bottom.
class GraphTabStrip : public QWidget
{
  Q_OBJECT

public:
  explicit GraphTabStrip(Qt::Orientation orientation = Qt::Vertical,
                         QWidget        *parent = nullptr);

  void set_tabs(const QStringList &names, int current);

  Qt::Orientation orientation() const { return this->orient; }

  // the current tab's surface, reaching a little into the card (widget space)
  QPainterPath current_tab_path() const;

  std::function<void(int)> on_selected; // a tab was clicked
  std::function<void()>    on_new;      // the "+" was clicked
  std::function<void(int, const QPoint &)>
      on_context_menu; // right click: tab, global pos

  static constexpr int thickness = 36; // across the strip, overlap included
  static constexpr int overlap = 2;    // drawn over the card's border

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

protected:
  bool event(QEvent *event) override;
  void leaveEvent(QEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;
  void paintEvent(QPaintEvent *event) override;
  void contextMenuEvent(QContextMenuEvent *event) override;
  void keyPressEvent(QKeyEvent *event) override;

private:
  struct Tab
  {
    QString               name;
    QRectF                rect;   // full (active) geometry, strip space
    std::unique_ptr<Anim> active; // 0: sitting back, 1: part of the editor
    std::unique_ptr<Anim> hover;
  };

  // strip space <-> widget space (a swap of x and y when vertical: its own
  // inverse)
  QTransform to_widget() const;
  qreal      length() const;

  void   layout_tabs();
  qreal  natural_width(const QString &name) const;
  void   retarget_hover(int next);
  int    tab_at(const QPointF &strip_pos) const;
  QRectF plus_rect() const;

  Qt::Orientation  orient;
  std::vector<Tab> tabs;
  int              current = -1;
  int              hovered = -1; // tab index, or -2 for the "+"
  int              pressed_index = -1;
  Anim             plus_hover{this, 0.0};
  Anim             press_t{this, 0.0};
  bool             plus_shown = true; // hidden when the tabs need its room
};

// The node editor's card with the tab strip laid over one of its edges (the
// left one for a vertical strip, the top one otherwise).
class TabbedCard : public QWidget
{
public:
  TabbedCard(QWidget *card, GraphTabStrip *strip, QWidget *parent = nullptr);

  // the card and its current tab as one shape, inset by this much
  QPainterPath outline(qreal inset) const;

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

protected:
  void resizeEvent(QResizeEvent *event) override;

private:
  QSize strip_extent() const;

  QWidget       *card;
  GraphTabStrip *strip;
};

} // namespace hesiod

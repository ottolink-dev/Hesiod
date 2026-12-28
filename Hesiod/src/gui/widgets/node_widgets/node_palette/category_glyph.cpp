/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include "hesiod/gui/widgets/node_widgets/node_icons.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette/category_glyph.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette/node_palette_style.hpp"

namespace hesiod
{

namespace np = node_palette;

void draw_category_glyph(QPainter      &painter,
                         const QRectF  &box,
                         const QColor  &color,
                         const QString &category)
{
  // a top-level category is written with a trailing slash: a node can share
  // its name ("Debug")
  if (paint_node_icon(painter, box, color, category + "/"))
    return;

  const qreal radius = box.width() * np::flyout_no_icon_dot / np::flyout_icon;
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(Qt::NoPen);
  painter.setBrush(color);
  painter.drawEllipse(box.center(), radius, radius);
  painter.restore();
}

void draw_node_glyph(QPainter      &painter,
                     const QRectF  &box,
                     const QColor  &color,
                     const QString &node_type,
                     const QString &category)
{
  if (!paint_node_icon(painter, box, color, node_type))
    draw_category_glyph(painter, box, color, category);
}

void draw_favorite_star(QPainter     &painter,
                        const QRectF &box,
                        const QColor &color,
                        bool          filled)
{
  if (box.isEmpty())
    return;

  // 5-pointed star on the same 16x16 grid as the "star" icon part
  static constexpr qreal pts[10][2] = {
      {8.0, 2.0},
      {9.7, 6.1},
      {14.0, 6.5},
      {10.7, 9.4},
      {11.7, 13.7},
      {8.0, 11.4},
      {4.3, 13.7},
      {5.3, 9.4},
      {2.0, 6.5},
      {6.3, 6.1},
  };

  QPainterPath path;
  path.moveTo(pts[0][0], pts[0][1]);
  for (int i = 1; i < 10; ++i)
    path.lineTo(pts[i][0], pts[i][1]);
  path.closeSubpath();

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.translate(box.topLeft());
  painter.scale(box.width() / node_icon::grid, box.height() / node_icon::grid);

  if (filled)
  {
    painter.setPen(QPen(color, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(color);
  }
  else
  {
    painter.setPen(QPen(color, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
  }

  painter.drawPath(path);
  painter.restore();
}

QIcon favorite_star_icon(const QColor &color, bool filled, int size)
{
  const qreal ratio = 2.0;
  QPixmap     pixmap(int(size * ratio), int(size * ratio));
  pixmap.setDevicePixelRatio(ratio);
  pixmap.fill(Qt::transparent);

  QPainter painter(&pixmap);
  draw_favorite_star(painter, QRectF(0.0, 0.0, size, size), color, filled);
  painter.end();

  return QIcon(pixmap);
}

} // namespace hesiod

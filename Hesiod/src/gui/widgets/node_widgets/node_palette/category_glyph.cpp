/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <QPainter>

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

} // namespace hesiod

/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <QColor>
#include <QRectF>
#include <QString>

class QPainter;

namespace hesiod
{

/** @brief A category's glyph on the node library's rail, drawn into @p box.
 *
 * The glyphs are the node icon set's (node_icons.hpp), the same ones the graph
 * and the node picker draw. A category the set does not know gets a small dot,
 * so the column still lines up.
 */
void draw_category_glyph(QPainter      &painter,
                         const QRectF  &box,
                         const QColor  &color,
                         const QString &category);

/** @brief The mark ahead of a node's name in the library's flyouts and search
 *  results, drawn into @p box.
 *
 * The node's own icon, or a sub-category's; failing that, the glyph of its
 * top-level category, as on the rail.
 *
 * @param node_type the node, or a sub-category's path for a sub-list's row
 * @param category the top-level category
 */
void draw_node_glyph(QPainter      &painter,
                     const QRectF  &box,
                     const QColor  &color,
                     const QString &node_type,
                     const QString &category);

} // namespace hesiod

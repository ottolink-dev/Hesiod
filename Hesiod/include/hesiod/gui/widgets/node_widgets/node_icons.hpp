/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <cstddef>

#include <QColor>
#include <QRectF>
#include <QString>

class QPainter;

namespace hesiod
{

// The units and inks of the node icons, the same wherever they are drawn
// (graph nodes, the node picker, the node library).
namespace node_icon
{
constexpr double grid = 16.0;           // a drawing's own units, on each side
constexpr double stroke = 1.25;         // line width, in those units
constexpr double soft_alpha = 0.45;     // strokes held back ("~"), of the ink's alpha
constexpr double soft_fill_alpha = 0.3; // shapes held back ("%"), of the ink's alpha
constexpr int    max_part_depth = 8;    // shared parts inside shared parts
constexpr int    max_alias_hops = 4;    // "=Other" entries leading to another one
} // namespace node_icon

/// One drawing of the node icon set: a name and its path text. The tables and
/// the little language they are written in are in node_icon_table.cpp.
struct NodeIconDef
{
  const char *name;
  const char *drawing;
};

extern const NodeIconDef node_icon_parts[];
extern const std::size_t node_icon_part_count;
extern const NodeIconDef node_icon_drawings[];
extern const std::size_t node_icon_drawing_count;

/** @brief True if @p name has a glyph of its own.
 *
 * @p name is a node type ("Abs") or a category path ("Erosion/Hydraulic"). A
 * top-level category is written with a trailing slash ("Debug/"), since a node
 * can have the same name as its category.
 */
bool has_node_icon(const QString &name);

/** @brief Draw the glyph for @p name into @p box, in @p color.
 *
 * A line drawing in one color, some parts of it held back; it is sharp at any
 * size and takes whatever color its surroundings call for. Returns false, and
 * draws nothing, if there is no glyph under that name.
 */
bool paint_node_icon(QPainter      &painter,
                     const QRectF  &box,
                     const QColor  &color,
                     const QString &name);

} // namespace hesiod

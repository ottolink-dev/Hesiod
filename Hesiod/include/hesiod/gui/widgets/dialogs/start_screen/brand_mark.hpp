/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <QtGlobal>

class QColor;
class QPainter;
class QPointF;
class QRectF;

namespace hesiod
{

struct ControlTones;

// The mark of Hesiod, a disc cut by two chevrons, drawn as paths rather than
// read from a picture, so it stays sharp at every display scale. upper is the
// part above the outer chevron, lower the part below it.
void draw_brand_mark(QPainter     &p,
                     const QRectF &box,
                     const QColor &upper,
                     const QColor &lower);

// The head of the start screen's rail: the mark, the name beside it and the
// line under them, all in the tones of the current theme. top_left is the
// corner of the mark, room the width they may take.
void draw_brand(QPainter &p, const QPointF &top_left, qreal room, const ControlTones &t);

} // namespace hesiod

/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>

#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>

#include "hesiod/gui/widgets/controls/control_tones.hpp"
#include "hesiod/gui/widgets/dialogs/start_screen/brand_mark.hpp"
#include "hesiod/gui/widgets/dialogs/start_screen/start_screen_style.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"
#include "meta_qt/ui/theme.hpp"

namespace ss = hesiod::start_screen;

namespace hesiod
{

namespace
{

struct MarkPaths
{
  QPainterPath upper;
  QPainterPath lower;
};

// Built once, on a disc of radius mark_path_scale around the origin: the
// boolean operations flatten curves into short lines, and at this size those
// lines are far below a pixel once the mark is scaled down to the rail.
const MarkPaths &mark_paths()
{
  static const MarkPaths paths = []()
  {
    const qreal r = ss::mark_path_scale;
    const qreal far = 3.0 * r; // well past the rim

    QPainterPath disc;
    disc.addEllipse(QPointF(0.0, 0.0), r, r);

    // the outer chevron: a straight cut from rim to rim
    const QPointF outer_apex(ss::mark_apex_x * r, ss::mark_outer_apex_y * r);
    QPainterPath  outer_line(outer_apex + QPointF(-far, far));
    outer_line.lineTo(outer_apex);
    outer_line.lineTo(outer_apex + QPointF(far, far));

    QPainterPathStroker outer_cut;
    outer_cut.setWidth(ss::mark_outer_width * r);
    outer_cut.setJoinStyle(Qt::MiterJoin);
    outer_cut.setCapStyle(Qt::FlatCap);
    const QPainterPath outer_gap = outer_cut.createStroke(outer_line);

    // everything above the outer chevron
    QPainterPath above(outer_apex + QPointF(-far, far));
    above.lineTo(outer_apex);
    above.lineTo(outer_apex + QPointF(far, far));
    above.lineTo(outer_apex + QPointF(far, -far));
    above.lineTo(outer_apex + QPointF(-far, -far));
    above.closeSubpath();

    // the inner chevron, inside the lower part
    const QPointF inner_apex(ss::mark_apex_x * r, ss::mark_inner_apex_y * r);
    const qreal   reach = ss::mark_inner_reach * r;
    QPainterPath  inner_line(inner_apex + QPointF(-reach, reach));
    inner_line.lineTo(inner_apex);
    inner_line.lineTo(inner_apex + QPointF(reach, reach));

    QPainterPathStroker inner_cut;
    inner_cut.setWidth(ss::mark_inner_width * r);
    inner_cut.setJoinStyle(Qt::MiterJoin);
    inner_cut.setCapStyle(Qt::RoundCap);
    const QPainterPath inner_gap = inner_cut.createStroke(inner_line).simplified();

    MarkPaths out;
    out.upper = disc.intersected(above).subtracted(outer_gap.simplified());
    out.lower = disc.subtracted(above)
                    .subtracted(outer_gap.simplified())
                    .subtracted(inner_gap);
    return out;
  }();
  return paths;
}

} // namespace

void draw_brand_mark(QPainter     &p,
                     const QRectF &box,
                     const QColor &upper,
                     const QColor &lower)
{
  const MarkPaths &paths = mark_paths();
  const qreal      radius = std::min(box.width(), box.height()) / 2.0;
  if (radius <= 0.0)
    return;

  p.save();
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(Qt::NoPen);
  p.translate(box.center());
  p.scale(radius / ss::mark_path_scale, radius / ss::mark_path_scale);
  p.fillPath(paths.upper, upper);
  p.fillPath(paths.lower, lower);
  p.restore();
}

void draw_brand(QPainter &p, const QPointF &top_left, qreal room, const ControlTones &t)
{
  const qreal  left = top_left.x();
  const qreal  top = top_left.y();
  const QRectF mark(left, top, ss::brand_height, ss::brand_height);

  draw_brand_mark(p, mark, mix_colors(t.ink, t.content, ss::brand_mark_upper), t.ink);

  // the name, set in type on every theme
  const qreal name_left = mark.right() + ss::brand_mark_gap;
  p.setFont(meta::qt::ui_font(ss::brand_name_size, true));
  p.setPen(t.ink);
  p.drawText(
      QRectF(name_left, top, std::max(0.0, left + room - name_left), ss::brand_height),
      Qt::AlignLeft | Qt::AlignVCenter,
      QStringLiteral("Hesiod"));

  p.setFont(meta::qt::ui_font(ss::brand_tagline_size));
  p.setPen(t.ink_faint);
  p.drawText(
      QRectF(left + 1.0, top + ss::brand_tagline_gap, room, ss::brand_tagline_height),
      Qt::AlignLeft | Qt::AlignVCenter,
      QStringLiteral("Procedural terrain design"));
}

} // namespace hesiod

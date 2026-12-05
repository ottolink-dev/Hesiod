/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>

#include <QEnterEvent>
#include <QFocusEvent>
#include <QPainter>

#include "meta_qt/ui/theme.hpp"

#include "hesiod/gui/widgets/post_process/post_dock_metrics.hpp"
#include "hesiod/gui/widgets/post_process/post_stage_scope.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"

namespace hesiod
{

PostStageScope::PostStageScope(PostEffect             effect,
                               const meta::qt::Theme &theme,
                               QWidget               *parent)
    : QAbstractButton(parent), effect(effect), theme(theme),
      glyph(canonical_post_glyph(effect))
{
  const QString name = QString::fromStdString(post_effect_info(effect).name);

  this->setFixedSize(post_dock::SCOPE_SIZE, post_dock::SCOPE_SIZE);
  this->setCursor(Qt::PointingHandCursor);
  this->setAttribute(Qt::WA_Hover);
  this->setFocusPolicy(Qt::TabFocus);
  this->setAccessibleName(QObject::tr("Remove %1").arg(name));
  this->setToolTip(QObject::tr("Remove %1").arg(name));

  // keyboard focus is the application's ring, with the field's corners
  this->setProperty("hsdFocusRadius", post_dock::SCOPE_RADIUS);
}

void PostStageScope::set_glyph(const PostEffectGlyph &new_glyph)
{
  if (new_glyph.a == this->glyph.a && new_glyph.b == this->glyph.b)
    return;

  this->glyph = new_glyph;
  this->update();
}

void PostStageScope::enterEvent(QEnterEvent *event)
{
  this->armed_t.to(1.0, motion::hover_in, motion::enter());
  QAbstractButton::enterEvent(event);
}

void PostStageScope::leaveEvent(QEvent *event)
{
  if (!this->hasFocus())
    this->armed_t.to(0.0, motion::hover_out, motion::enter());
  QAbstractButton::leaveEvent(event);
}

void PostStageScope::focusInEvent(QFocusEvent *event)
{
  this->armed_t.to(1.0, motion::focus_in, motion::enter());
  QAbstractButton::focusInEvent(event);
}

void PostStageScope::focusOutEvent(QFocusEvent *event)
{
  if (!this->underMouse())
    this->armed_t.to(0.0, motion::focus_out, motion::enter());
  QAbstractButton::focusOutEvent(event);
}

void PostStageScope::paintEvent(QPaintEvent *)
{
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const meta::qt::Theme &th = this->theme;
  const qreal            t = std::clamp(this->armed_t.value(), 0.0, 1.0);
  const QRectF           well = QRectF(this->rect()).adjusted(0.5, 0.5, -0.5, -0.5);

  // the field of a slider row: its surface lifting a little under the
  // pointer, its outline only a shade off the surface
  painter.setPen(QPen(mix_colors(th.slider_field_border,
                                 th.field_border_hover,
                                 th.slider_border_hover * t),
                      1));
  painter.setBrush(this->isDown()
                       ? th.field_editing
                       : mix_colors(th.field, th.field_hover, th.slider_field_hover * t));
  painter.drawRoundedRect(well, post_dock::SCOPE_RADIUS, post_dock::SCOPE_RADIUS);

  // the trace and the cross trade places rather than swap
  const qreal  inset = post_dock::SCOPE_INSET;
  const QRectF box = QRectF(this->rect()).adjusted(inset, inset, -inset, -inset);

  if (t < 1.0)
  {
    painter.setOpacity(1.0 - t);
    paint_post_glyph(painter, box, this->effect, this->glyph, th.ink_icon);
  }

  if (t > 0.0)
  {
    const QPointF c = well.center();
    const qreal   d = post_dock::CROSS_ARM * (0.75 + 0.25 * t);

    painter.setOpacity(t);
    painter.setPen(
        QPen(th.ink_primary, post_glyph_stroke(box), Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(c + QPointF(-d, -d), c + QPointF(d, d));
    painter.drawLine(c + QPointF(-d, d), c + QPointF(d, -d));
  }
}

} // namespace hesiod

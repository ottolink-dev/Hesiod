/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>

#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>

#include "meta_qt/ui/theme.hpp"

#include "hesiod/gui/widgets/post_process/post_dock_metrics.hpp"
#include "hesiod/gui/widgets/post_process/post_effect_chip.hpp"
#include "hesiod/gui/widgets/post_process/post_effect_glyph.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"

namespace hesiod
{

PostEffectChip::PostEffectChip(PostEffect             effect,
                               const meta::qt::Theme &theme,
                               QWidget               *parent)
    : QAbstractButton(parent), effect(effect), theme(theme)
{
  const PostEffectInfo &info = post_effect_info(effect);

  this->setCheckable(true);
  this->setFixedSize(post_dock::CHIP_SIZE, post_dock::CHIP_SIZE);
  this->setCursor(Qt::PointingHandCursor);
  this->setAttribute(Qt::WA_Hover);
  this->setFocusPolicy(Qt::TabFocus);
  this->setAccessibleName(QString::fromStdString(info.name));
  this->setToolTip(QString::fromStdString(info.name + ": " + info.hint));

  // keyboard focus is the application's ring, with the plate's corners
  this->setProperty("hsdFocusRadius", post_dock::CHIP_RADIUS);
}

void PostEffectChip::enterEvent(QEnterEvent *event)
{
  if (this->on_hover)
    this->on_hover(true);
  QAbstractButton::enterEvent(event);
}

void PostEffectChip::leaveEvent(QEvent *event)
{
  this->press_t.to(0.0, motion::press_out, motion::enter());

  if (this->on_hover)
    this->on_hover(false);
  QAbstractButton::leaveEvent(event);
}

void PostEffectChip::mousePressEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton)
    this->press_t.to(1.0, motion::press_in, motion::enter());
  QAbstractButton::mousePressEvent(event);
}

void PostEffectChip::mouseReleaseEvent(QMouseEvent *event)
{
  this->press_t.to(0.0, motion::press_out, motion::enter());
  QAbstractButton::mouseReleaseEvent(event);
}

void PostEffectChip::paintEvent(QPaintEvent *)
{
  // Followed from here rather than from toggled(): the dock sets the check
  // state with signals blocked when it syncs from the model, and the chip
  // has to move for an undo just as it does for a click. The first paint
  // seats the state, there is nothing to animate from yet.
  if (!this->seated)
  {
    this->seated = true;
    this->lit_target = this->isChecked();
    this->lit_t.set(this->lit_target ? 1.0 : 0.0);
  }
  else if (this->lit_target != this->isChecked())
  {
    this->lit_target = this->isChecked();
    if (this->lit_target)
      this->lit_t.to(1.0, motion::rail_active_in, motion::enter());
    else
      this->lit_t.to(0.0, motion::rail_active_out, motion::enter());
  }

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const qreal on = std::clamp(this->lit_t.value(), 0.0, 1.0);
  const qreal over = this->heat ? std::clamp(this->heat(), 0.0, 1.0) : 0.0;
  const qreal held = std::clamp(this->press_t.value(), 0.0, 1.0);

  // one gray plate: the deeper of hover and in the chain, a little more held
  const qreal plate = std::max(post_dock::HOVER_PLATE * over,
                               post_dock::ACTIVE_PLATE * on) +
                      post_dock::PRESS_PLATE * held;
  if (plate > 0.002)
  {
    painter.setPen(Qt::NoPen);
    painter.setBrush(with_alpha(this->theme.ink_primary, plate));
    painter.drawRoundedRect(QRectF(this->rect()),
                            post_dock::CHIP_RADIUS,
                            post_dock::CHIP_RADIUS);
  }

  const qreal inset = post_dock::GLYPH_INSET;
  paint_post_glyph(
      painter,
      QRectF(this->rect()).adjusted(inset, inset, -inset, -inset),
      this->effect,
      canonical_post_glyph(this->effect),
      mix_colors(this->theme.ink_dim, this->theme.ink_primary, std::max(on, over)));
}

} // namespace hesiod

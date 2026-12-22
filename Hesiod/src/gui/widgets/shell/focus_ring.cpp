/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>

#include <QPainter>

#include "hesiod/gui/widgets/controls/control_tones.hpp"
#include "hesiod/gui/widgets/shell/focus_ring.hpp"
#include "hesiod/gui/widgets/shell/shell_style.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"

namespace hesiod
{

FocusRing::FocusRing(QWidget *window) : QWidget(window), fade(this, 0.0)
{
  this->setAttribute(Qt::WA_TransparentForMouseEvents);
  this->setAttribute(Qt::WA_NoSystemBackground);
  this->setFocusPolicy(Qt::NoFocus);
  this->hide();

  this->radius = this->from_radius = this->to_radius = shell::focus_ring_corner;

  this->glide.on_tick = [this]() { this->place(); };
  this->fade.on_done = [this]()
  {
    if (this->fade.value() <= 0.001)
      this->hide();
  };
}

void FocusRing::aim(const QRect &rect, qreal corner, bool with_glide)
{
  const bool showing = this->isVisible() && this->fade.target() > 0.5;

  this->to = rect;
  this->to_radius = corner;
  if (showing && with_glide && motion::enabled())
  {
    this->from = this->geometry();
    this->from_radius = this->radius;
    this->glide.set(0.0);
    this->glide.to(1.0, motion::focus_glide, motion::change());
  }
  else
  {
    this->from = rect;
    this->from_radius = corner;
    this->radius = corner;
    this->glide.set(1.0);
    this->setGeometry(rect);
    this->update();
  }

  this->show();
  this->raise();
  if (!showing)
    this->fade.to(1.0, motion::focus_in, motion::enter());
}

void FocusRing::dismiss()
{
  if (!this->isVisible() || this->fade.target() < 0.5)
    return;
  this->fade.to(0.0, motion::focus_out, motion::leave());
}

void FocusRing::paintEvent(QPaintEvent *)
{
  const ControlTones t = control_tones();

  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  p.setOpacity(std::clamp(this->fade.value(), 0.0, 1.0));

  const qreal  inset = shell::focus_ring_inset;
  const QRectF box = QRectF(this->rect()).adjusted(inset, inset, -inset, -inset);
  const qreal  r = std::min<qreal>(this->radius + shell::focus_ring_gap,
                                  box.height() / 2.0);

  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(with_alpha(t.ink_dim, shell::focus_ring_alpha), shell::focus_ring_pen));
  p.drawRoundedRect(box, r, r);
}

void FocusRing::place()
{
  const qreal t = this->glide.value();
  auto        lerp = [t](int a, int b) { return int(std::lround(a + (b - a) * t)); };
  this->radius = this->from_radius + (this->to_radius - this->from_radius) * t;
  this->setGeometry(lerp(this->from.x(), this->to.x()),
                    lerp(this->from.y(), this->to.y()),
                    lerp(this->from.width(), this->to.width()),
                    lerp(this->from.height(), this->to.height()));
  this->update();
}

} // namespace hesiod

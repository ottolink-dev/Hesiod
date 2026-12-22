/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#include <algorithm>
#include <cmath>

#include <QEnterEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

#include "meta_qt/ui/theme.hpp"
#include "qtr/light.hpp"

#include "hesiod/gui/widgets/controls/control_tones.hpp"
#include "hesiod/gui/widgets/shell/shell_style.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"
#include "hesiod/gui/widgets/viewers/viewport/sun_dome.hpp"
#include "hesiod/gui/widgets/viewers/viewport/viewport_style.hpp"

namespace hesiod::viewport
{

namespace
{

qreal clamped_elevation(float elevation)
{
  return std::clamp(double(elevation), 0.0, 90.0);
}

// `color` at `alpha` at the gradient's center, fading to nothing at its radius
// with no slope left (beyond it the gradient pads with the last, empty stop)
void fade_out(QRadialGradient &gradient, const QColor &color, qreal alpha)
{
  for (int i = 0; i <= sun_dome_glow_stops; ++i)
  {
    const qreal at = qreal(i) / sun_dome_glow_stops;
    gradient.setColorAt(
        at,
        with_alpha(color, alpha * std::pow(1.0 - at, sun_dome_glow_falloff)));
  }
}

} // namespace

SunDome::SunDome(meta::Attribute<float> *azimuth,
                 meta::Attribute<float> *elevation,
                 QWidget                *parent,
                 bool                    tinted)
    : QWidget(parent), azimuth(azimuth), elevation(elevation), tinted(tinted)
{
  this->setObjectName("sunDome"); // for the stylesheets (transparent background)
  this->setAttribute(Qt::WA_NoSystemBackground);
  this->setAutoFillBackground(false);
  this->setFixedSize(sun_dome_size, sun_dome_size);
  this->setCursor(Qt::CrossCursor);
  this->setFocusPolicy(Qt::StrongFocus);
  // the arrows move the sun; the focus ring is a circle around the dial
  this->setProperty("hsdArrowKeys", true);
  this->setProperty("hsdFocusRadius", sun_dome_size / 2.0 + shell::focus_ring_gap);
  this->setToolTip(
      "Drag, or use the arrow keys, to move the sun. Center: overhead, rim: horizon.");

  if (azimuth)
    this->connections.push_back(
        azimuth->value_changed.subscribe([this](const float &) { this->update(); }));
  if (elevation)
    this->connections.push_back(
        elevation->value_changed.subscribe([this](const float &) { this->update(); }));
}

qreal sun_dome_radius(const QRectF &box)
{
  return std::min(box.width(), box.height()) / 2.0 - sun_dome_margin;
}

QPointF sun_dome_position(const QRectF &box, float azimuth, float elevation)
{
  const qreal az = azimuth * kPi / 180.0;
  const qreal r = (1.0 - clamped_elevation(elevation) / 90.0) * sun_dome_radius(box);
  // renderer: x = cos(el) sin(az), z = cos(el) cos(az); z points at the
  // viewer, which is down on this view
  return box.center() + QPointF(std::sin(az) * r, std::cos(az) * r);
}

void draw_sun_dome(QPainter           &p,
                   const QRectF       &box,
                   float               azimuth,
                   float               elevation,
                   bool                tinted,
                   qreal               hover,
                   const ControlTones &t)
{
  p.save();
  p.setRenderHint(QPainter::Antialiasing);

  const QPointF c = box.center();
  const qreal   r = sun_dome_radius(box);
  const QPointF sun = sun_dome_position(box, azimuth, elevation);
  hover = std::clamp(hover, 0.0, 1.0);

  // the light at this elevation: white overhead, orange at the horizon
  const qtr::SunLight light = qtr::sun_light(
      float(clamped_elevation(elevation) * kPi / 180.0));
  const QColor white(255, 255, 255);
  const QColor tint = tinted ? QColor::fromRgbF(light.tint.r, light.tint.g, light.tint.b)
                             : white;
  const qreal  warmth = tinted ? std::clamp(sun_dome_warmth_gain *
                                               (1.0 - double(light.tint.b)),
                                           0.0,
                                           1.0)
                               : 0.0;

  QPainterPath disc;
  disc.addEllipse(c, r, r);

  // the dial: a well, a step darker than the panel it sits in
  p.setPen(Qt::NoPen);
  p.setBrush(mix_colors(t.field, t.sidebar, sun_dome_well_depth));
  p.drawPath(disc);

  // the sky around the sun: a soft pool of its light that travels with it. It
  // never fills the dial, so a sun at the zenith does not turn it pale.
  {
    p.save();
    p.setClipPath(disc);
    QRadialGradient sky(sun, r * sun_dome_sky_reach);
    fade_out(sky, tint, sun_dome_sky_alpha + sun_dome_sky_alpha_warm * warmth);
    p.setBrush(sky);
    p.drawRect(box);
    p.restore();
  }

  // elevation rings at 30 and 60 degrees, and the compass cross
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(with_alpha(t.ink, sun_dome_ring_alpha), 1, Qt::DashLine));
  for (const qreal ring : {30.0, 60.0})
  {
    const qreal ring_r = (1.0 - ring / 90.0) * r;
    p.drawEllipse(c, ring_r, ring_r);
  }
  p.drawLine(c + QPointF(-r, 0), c + QPointF(r, 0));
  p.drawLine(c + QPointF(0, -r), c + QPointF(0, r));

  // the rim, a little brighter under the pointer
  p.setPen(QPen(mix_colors(t.border, t.ink_dim, sun_dome_rim_hover * hover),
                sun_dome_rim_pen));
  p.drawPath(disc);

  p.setPen(with_alpha(t.ink,
                      sun_dome_letter_alpha +
                          (sun_dome_letter_alpha_hover - sun_dome_letter_alpha) * hover));
  p.setFont(meta::qt::ui_font(sun_dome_letter_size, true));
  const qreal cell = sun_dome_letter_box;
  const qreal reach = r - sun_dome_letter_inset - cell / 2.0; // a letter's center, from c
  auto        letter = [&](const QPointF &at, const char *text)
  {
    p.drawText(QRectF(at.x() - cell / 2.0, at.y() - cell / 2.0, cell, cell),
               Qt::AlignCenter,
               text);
  };
  letter(c + QPointF(0, -reach), "N");
  letter(c + QPointF(0, reach), "S");
  letter(c + QPointF(reach, 0), "E");
  letter(c + QPointF(-reach, 0), "W");

  // the sun: glow, then disc, both in the light's own color
  const QColor    body = mix_colors(tint, white, sun_dome_body_white);
  const qreal     halo_r = sun_dome_halo + sun_dome_halo_hover * hover;
  QRadialGradient glow(sun, halo_r);
  fade_out(glow, body, sun_dome_halo_alpha + sun_dome_halo_alpha_hover * hover);
  p.setPen(Qt::NoPen);
  p.setBrush(glow);
  p.save();
  p.setClipPath(disc); // the glow is light in the sky: it stops at the horizon
  p.drawEllipse(sun, halo_r, halo_r);
  p.restore();

  const qreal sun_r = sun_dome_sun + sun_dome_sun_hover * hover;
  p.setBrush(body);
  p.setPen(QPen(
      with_alpha(white, sun_dome_sun_edge_alpha + sun_dome_sun_edge_alpha_hover * hover),
      sun_dome_sun_pen));
  p.drawEllipse(sun, sun_r, sun_r);
  p.restore();
}

void SunDome::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  draw_sun_dome(p,
                QRectF(this->rect()),
                this->azimuth ? this->azimuth->value() : 0.f,
                this->elevation_degrees(),
                this->tinted,
                this->hover_t.value(),
                control_tones());
}

void SunDome::enterEvent(QEnterEvent *event)
{
  this->hover_t.to(1.0, motion::hover_in, motion::enter());
  QWidget::enterEvent(event);
}

void SunDome::leaveEvent(QEvent *event)
{
  this->hover_t.to(0.0, motion::hover_out, motion::enter());
  QWidget::leaveEvent(event);
}

void SunDome::mousePressEvent(QMouseEvent *event) { this->drag_to(event->position()); }

void SunDome::mouseMoveEvent(QMouseEvent *event)
{
  if (event->buttons() & Qt::LeftButton)
    this->drag_to(event->position());
}

void SunDome::keyPressEvent(QKeyEvent *event)
{
  QPointF push;
  switch (event->key())
  {
  case Qt::Key_Left:
    push = QPointF(-1, 0);
    break;
  case Qt::Key_Right:
    push = QPointF(1, 0);
    break;
  case Qt::Key_Up:
    push = QPointF(0, -1);
    break;
  case Qt::Key_Down:
    push = QPointF(0, 1);
    break;
  default:
    QWidget::keyPressEvent(event);
    return;
  }

  // in units of the dial's radius
  const qreal   step = (event->modifiers() & Qt::ShiftModifier) ? sun_dome_step_fine
                                                                : sun_dome_step;
  const QPointF c = QRectF(this->rect()).center();
  const qreal   r = this->radius();
  const QPointF now = (this->sun_position() - c) / r;

  // Against the rim and pushed further out: the key is not ours, and the focus
  // navigator moves the focus on. Pushed along the rim, the sun slides round it.
  const qreal at = std::hypot(now.x(), now.y());
  if (at > sun_dome_rim_reach && QPointF::dotProduct(push, now / at) > sun_dome_outward)
  {
    event->ignore();
    return;
  }

  QPointF     next = now + push * step;
  const qreal length = std::hypot(next.x(), next.y());
  if (length > 1.0)
    next /= length;

  this->drag_to(c + next * r);
  event->accept();
}

qreal SunDome::radius() const { return sun_dome_radius(QRectF(this->rect())); }

float SunDome::elevation_degrees() const
{
  return this->elevation ? this->elevation->value() : sun_dome_default_elevation;
}

QPointF SunDome::sun_position() const
{
  return sun_dome_position(QRectF(this->rect()),
                           this->azimuth ? this->azimuth->value() : 0.f,
                           this->elevation_degrees());
}

void SunDome::drag_to(const QPointF &pos)
{
  const qreal r_dial = this->radius();
  if (r_dial <= 0.0)
    return;

  const QPointF c = QRectF(this->rect()).center();
  const QPointF d = (pos - c) / r_dial;
  const qreal   r = std::min(1.0, std::hypot(d.x(), d.y()));
  const qreal   el = (1.0 - r) * 90.0;
  const qreal   az = std::atan2(d.x(), d.y()) * 180.0 / kPi;

  if (this->azimuth && r > 1e-3)
    this->azimuth->set_value(float(az));
  if (this->elevation)
    this->elevation->set_value(float(el));
  this->update();
}

} // namespace hesiod::viewport

/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#pragma once
#include <vector>

#include <QPointF>
#include <QRectF>
#include <QWidget>

#include "meta/core/attribute_container.hpp"

#include "hesiod/gui/motion/motion.hpp"

class QPainter;

namespace hesiod
{
struct ControlTones;
}

namespace hesiod::viewport
{

// =====================================
// SunDome: move the sun around the sky
// =====================================

// The sky seen from below, as on a star chart: the center is the zenith, the
// rim the horizon, north up. Dragging places the sun; its bearing is the
// azimuth, and its distance from the center grows evenly with the angle down
// from the zenith, so the rings are evenly spaced and the low sun -- the part
// of the sky a terrain is usually lit from -- gets as much room on the dial as
// the high sun.
//
// The dial itself is gray. What changes with the sun is its color: the same
// qtr::sun_light() the renderer lights the terrain with (the 3D view turns
// "sun_light_from_elevation" on), so a sun pushed to the rim is the orange of
// a sundown both here and in the view. `tinted` is off for the 2D view, whose
// hillshade has no colored light.
//
// Keyboard: the arrow keys push the sun across the dial, Shift in fine steps.
// Pushing outward at the rim is left unused, so the focus moves on.
class SunDome final : public QWidget
{
  Q_OBJECT

public:
  SunDome(meta::Attribute<float> *azimuth,
          meta::Attribute<float> *elevation,
          QWidget                *parent,
          bool                    tinted = true);

protected:
  void paintEvent(QPaintEvent *event) override;
  void enterEvent(QEnterEvent *event) override;
  void leaveEvent(QEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void keyPressEvent(QKeyEvent *event) override;

private:
  qreal   radius() const;
  float   elevation_degrees() const;
  QPointF sun_position() const;
  void    drag_to(const QPointF &pos);

  meta::Attribute<float>            *azimuth = nullptr;
  meta::Attribute<float>            *elevation = nullptr;
  bool                               tinted = true;
  Anim                               hover_t{this, 0.0};
  std::vector<meta::EventConnection> connections;
};

// The dial in `box` (the dial is centered, its radius sun_dome_radius()), for
// a sun at `azimuth` and `elevation` in degrees, `hover` in [0, 1]. SunDome
// paints with it; free so it can be drawn with given tones.
void draw_sun_dome(QPainter           &p,
                   const QRectF       &box,
                   float               azimuth,
                   float               elevation,
                   bool                tinted,
                   qreal               hover,
                   const ControlTones &t);

qreal   sun_dome_radius(const QRectF &box);
QPointF sun_dome_position(const QRectF &box, float azimuth, float elevation);

} // namespace hesiod::viewport

/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

#include <QColor>
#include <QPainter>
#include <QString>

#include "hesiod/gui/widgets/rail/rail_style.hpp"

namespace meta::qt
{
struct Theme;
}

// Shared by the viewport toolbar's pieces (rail, panels): the tools, colours
// and icons. The rail's edges and metrics are the generic ones of rail_style.
namespace hesiod::viewport
{

using namespace hesiod::rail;

// --- tools (rail entries); values are persisted nowhere, order is free
enum Tool : int
{
  ToolView2D, // the 2D / 3D switch: two cells sharing one sliding highlight
  ToolView3D,
  ToolResolution,
  ToolLighting,
  ToolCamera,
  ToolDisplay,
  ToolMaterial,
  ToolWater,
  ToolSky,
  ToolLighting2D,
  ToolColormap2D,
  ToolPreview, // which node outputs the view shows (hosts the viewer's own rows)
  ToolMore
};

constexpr double kPi = std::numbers::pi;

// --- sun dome (SunDome), in logical pixels; its hover durations are in motion.hpp
constexpr int   sun_dome_size = 184;    // the widget is square, the dial centered in it
constexpr qreal sun_dome_margin = 12.0; // room around the dial for a sun on the rim
constexpr qreal sun_dome_rim_pen = 1.0;
constexpr qreal sun_dome_ring_alpha = 0.09;         // elevation rings and compass cross
constexpr qreal sun_dome_letter_alpha = 0.42;       // N, E, S, W at rest
constexpr qreal sun_dome_letter_alpha_hover = 0.58; // and under the pointer
constexpr int   sun_dome_letter_size = 10;          // their font size
constexpr qreal sun_dome_letter_box = 14.0;         // the box each letter is centered in
constexpr qreal sun_dome_letter_inset = 4.0;        // from the rim inward
// the dial: from the field tone toward the sidebar
constexpr qreal sun_dome_well_depth = 0.35;
constexpr qreal sun_dome_rim_hover = 0.45; // the rim: from the border toward the dim ink
constexpr qreal sun_dome_sky_reach = 1.05; // the light around the sun, in dial radii
constexpr qreal sun_dome_sky_alpha = 0.30; // its strength at the sun, for a white sun
constexpr qreal sun_dome_sky_alpha_warm = 0.22; // added for a sun on the horizon
// The light around the sun and its glow fade as (1 - t)^falloff, t from the
// sun to the gradient's radius, sampled at this many stops: the fade reaches
// zero with no slope left, so it has no visible end.
constexpr qreal sun_dome_glow_falloff = 2.4;
constexpr int   sun_dome_glow_stops = 12;
// warmth: how far the light's blue is down, scaled
constexpr qreal sun_dome_warmth_gain = 1.1;
// the sun's disc: the light's color, this far toward white
constexpr qreal sun_dome_body_white = 0.22;
constexpr qreal sun_dome_halo = 22.0;      // the glow around the sun, its radius
constexpr qreal sun_dome_halo_hover = 4.0; // grown under the pointer
constexpr qreal sun_dome_halo_alpha = 0.50;
constexpr qreal sun_dome_halo_alpha_hover = 0.12;
constexpr qreal sun_dome_sun = 9.5; // the sun's disc, its radius
constexpr qreal sun_dome_sun_hover = 0.6;
constexpr qreal sun_dome_sun_pen = 1.25;
constexpr qreal sun_dome_sun_edge_alpha = 0.59; // the white edge around the disc
constexpr qreal sun_dome_sun_edge_alpha_hover = 0.16;
constexpr qreal sun_dome_step = 0.05;       // an arrow key, in dial radii
constexpr qreal sun_dome_step_fine = 0.01;  // with Shift
constexpr qreal sun_dome_rim_reach = 0.995; // a sun this far out counts as on the rim
// an arrow pushing this much outward at the rim is left to the focus navigator
constexpr qreal sun_dome_outward = 0.7;
// degrees, for a dome without an elevation setting
constexpr float sun_dome_default_elevation = 45.f;

// icons (data/icons/vp_*.svg, settings_backup_restore), in `ink`
void paint_icon(QPainter &p, int tool, const QRectF &r, const QColor &ink);
void paint_reset(QPainter &p, const QPointF &c, qreal size, const QColor &ink);

QString                tool_title(int tool);
const meta::qt::Theme &viewport_theme(); // per-section accents for the panels
std::string            resolution_label(int res);

} // namespace hesiod::viewport

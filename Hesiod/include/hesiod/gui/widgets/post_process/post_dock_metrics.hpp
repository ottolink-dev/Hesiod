/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once

/// Sizes and tones the pieces of the post-process dock share, sizes in logical
/// pixels. Durations are the shared ones in motion.hpp.
namespace hesiod::post_dock
{

inline constexpr int SCOPE_SIZE = 23;  ///< the display at the head of a stage, odd so
                                       ///< the wire runs through its middle
inline constexpr int GUTTER = 32;      ///< the scope and the gap to the stage's rows
inline constexpr int STAGE_PAD = 2;    ///< air above and below a stage
inline constexpr int CHIP_SIZE = 24;   ///< a tray toggle
inline constexpr int CHIP_GAP = 2;     ///< between toggles of one family
inline constexpr int GROUP_GAP = 11;   ///< between families, a divider sits in it
inline constexpr int TRAY_HEIGHT = 34; ///< the tray, on one line

inline constexpr int    CHIP_RADIUS = 6;       ///< a toggle's plate
inline constexpr int    SCOPE_RADIUS = 6;      ///< a scope, as a value field's corners
inline constexpr double GLYPH_INSET = 4.0;     ///< toggle edge to glyph: a 16 px glyph
inline constexpr double SCOPE_INSET = 4.5;     ///< scope edge to its trace
inline constexpr double CROSS_ARM = 3.0;       ///< half the scope's remove cross
inline constexpr int    DIVIDER_HEIGHT = 14;   ///< the hairline between families
inline constexpr double TERMINAL_RADIUS = 3.0; ///< the chain's end on the tray
inline constexpr int    PRESET_HEIGHT = 24;    ///< a range stage's preset buttons
inline constexpr int    PRESET_RADIUS = 6;

// Plates and inks, as the ink laid over whatever surface the dock sits on, so
// they come out gray on a card and on a bare panel alike; the toolbars use the
// same steps (rail_style.hpp).
inline constexpr double HOVER_PLATE = 0.075;  ///< a toggle under the pointer
inline constexpr double ACTIVE_PLATE = 0.16;  ///< a toggle in the chain
inline constexpr double PRESS_PLATE = 0.05;   ///< added while held
inline constexpr double PRESET_PLATE = 0.06;  ///< a preset button at rest
inline constexpr double PRESET_HOVER = 0.11;  ///< and under the pointer
inline constexpr double PRESET_PRESS = 0.035; ///< and held
inline constexpr double
    WIRE_ALPHA = 0.35;                   ///< the wire through the stages, of the dim ink
inline constexpr double THUMB_INK = 0.7; ///< a range thumb, from the field toward the ink

/// Dynamic property a stage row sets to say where its first line is centered.
inline constexpr char HEAD_CENTRE_PROPERTY[] = "stage_head_centre";

} // namespace hesiod::post_dock

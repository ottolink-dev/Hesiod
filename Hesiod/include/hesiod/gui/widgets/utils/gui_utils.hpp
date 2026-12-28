/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <QApplication>
#include <QColor>
#include <QGridLayout>
#include <QImage>
#include <QLayout>
#include <QWidget>

#include "hesiod/gui/theme/node_palette_palette.hpp"

namespace hesiod
{

void add_qmenu_spacer(QMenu *menu, int height = 8);

void apply_global_style(QApplication &app);

void apply_graph_style();

// Linear blend of two colours, alpha included; `amount` is clamped to [0, 1].
QColor mix_colors(const QColor &from, const QColor &to, qreal amount);

// The same colour at another opacity, `alpha` in [0, 1].
QColor with_alpha(QColor color, qreal alpha);

// Border of the rounded pane cards, and of the popups and dialogs drawn to
// match them. The stylesheet's COLOR_PANEL_BORDER is this same colour.
QColor panel_border_color();

// Text and glyphs on an accent fill (a primary button, a selection). The
// accent may be light or dark depending on the theme, so the ink is whichever
// of near-black and white reads better on it, never a fixed white. The
// stylesheet's COLOR_ON_ACCENT is this same color.
QColor on_accent_color();

// Tones of the active theme that apply_global_style() derives for the
// stylesheet, for the widgets that paint or frame a popup themselves: the
// fill of the floating surfaces (COLOR_POPUP), the row under the pointer in a
// menu (COLOR_MENU_HOVER), and the quiet line used for separators inside a
// popup and for its edge (COLOR_SEAM).
QColor popup_color();
QColor menu_hover_color();
QColor seam_color();

/** @brief Switch interface motion on or off across the application.
 *
 * Covers the animation clock, the effects Qt has of its own and any node
 * palette sidebar that is already open. Called at startup and again whenever
 * the setting changes, because "disable animations" that only applies to
 * windows opened afterwards reads as the setting not working.
 */
void apply_animation_settings(bool enabled);

/// The node palette style currently configured in the application settings.
NodePalettePalette current_node_palette_palette();

/** @brief Accent color configured for the user-defined Favorite category. */
QColor favorite_category_color();

/** @brief Replace the user's favorite node list, sync every open node list
 *  widget across all tabs, and persist immediately to application settings.
 */
void apply_favorite_nodes(const std::vector<std::string> &favorites);

/** @brief Add or remove @p node_type from the user's favorites, sync every open
 *  node list widget, and persist immediately. Returns the new favorite state.
 */
bool toggle_favorite_node(const std::string &node_type);

void clear_layout(QLayout *layout);

int get_column_count(QGridLayout *layout);
int get_row_count(QGridLayout *layout);

void resize_font(QWidget *widget, int relative_size_modification);

// to the widget only, block propagation
void set_style(QWidget *widget, const std::string &style);

void render_widget_screenshot(QWidget              *widget,
                              const std::string    &fname,
                              const QSize          &size = QSize(),
                              std::function<void()> post_render_callback = nullptr);

int   float_to_slider_pos(float v, float min, float max, int slider_steps);
float slider_pos_to_float(int pos, float min, float max, int slider_steps);

bool save_heightmap(const QImage                &src,
                    const std::filesystem::path &path,
                    float                        aspectRatio);

} // namespace hesiod

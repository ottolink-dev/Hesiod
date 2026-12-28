/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>

#include <QColorSpace>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QPushButton>
#include <QTextBrowser>
#include <QWidget>
#include <QWidgetAction>

#include <QApplication>

#include "gnodegui/fade.hpp"
#include "meta_qt/ui/glide.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/motion/motion.hpp"
#include "hesiod/gui/theme/oklch.hpp"
#include "hesiod/gui/widgets/controls/control_tones.hpp"
#include "hesiod/gui/widgets/node_widgets/node_library_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette/node_palette_style.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette_sidebar.hpp"
#include "hesiod/gui/widgets/rail/rail_style.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/utils.hpp"

namespace hesiod
{

QColor mix_colors(const QColor &from, const QColor &to, qreal amount)
{
  amount = std::clamp(amount, 0.0, 1.0);
  return QColor::fromRgbF(from.redF() + (to.redF() - from.redF()) * amount,
                          from.greenF() + (to.greenF() - from.greenF()) * amount,
                          from.blueF() + (to.blueF() - from.blueF()) * amount,
                          from.alphaF() + (to.alphaF() - from.alphaF()) * amount);
}

QColor with_alpha(QColor color, qreal alpha)
{
  color.setAlphaF(std::clamp(alpha, 0.0, 1.0));
  return color;
}

QColor panel_border_color()
{
  const auto &colors = HSD_CTX.app_settings.colors;
  return mix_colors(colors.bg_primary, colors.border, 0.38);
}

QColor on_accent_color()
{
  const auto &colors = HSD_CTX.app_settings.colors;

  // near-black in the ground's own hue, never more tinted than the ground: on
  // a neutral theme the ink is a neutral gray
  const oklch::Lch ground = oklch::to_lch(colors.bg_primary);
  const QColor     dark = oklch::from_lch({0.16, std::min(0.008, ground.C), ground.h});
  const QColor     light(255, 255, 255);
  return oklch::contrast(dark, colors.accent) >= oklch::contrast(light, colors.accent)
             ? dark
             : light;
}

void apply_animation_settings(bool enabled)
{
  Logger::log()->trace("apply_animation_settings: {}", enabled);

  // Menus, combo lists and tooltips get their entrance from MenuAnimator
  // (menu_animator.hpp). Qt's own effects animate a grabbed screenshot and
  // would run on top of it, so they stay off whatever the setting says.
  for (const Qt::UIEffect effect : {Qt::UI_AnimateMenu,
                                    Qt::UI_FadeMenu,
                                    Qt::UI_AnimateCombo,
                                    Qt::UI_AnimateTooltip,
                                    Qt::UI_FadeTooltip})
    QApplication::setEffectEnabled(effect, false);
  QApplication::setEffectEnabled(Qt::UI_AnimateToolBox, enabled);

  // the shared animation clock (motion.hpp): with motion off, everything
  // that is driven by it lands on its end state at once
  motion::set_enabled(enabled);

  // same for the fades in the node graph and the property panel, they
  // have their own switch
  gngui::Fade::set_enabled(enabled);
  meta::qt::Glide::set_enabled(enabled);

  // reach the sidebars that already exist: a motion setting that only applies
  // to widgets created later looks like it did nothing
  NodePalettePalette style = current_node_palette_palette();
  style.animations = enabled;
  NodePaletteSidebar::restyle_all(style);
}

NodePalettePalette current_node_palette_palette()
{
  NodePalettePalette style = HSD_CTX.app_settings.node_palette;
  style.animations = HSD_CTX.app_settings.interface.enable_ui_animations;

  // The library floats in the graph editor like the toolbar beside it, so it
  // takes the toolbar's surface, outline and plates: its rows are that surface
  // at rest and lift under the pointer as a tool does, the search is a well,
  // a flyout is a popup.
  const auto        &colors = HSD_CTX.app_settings.colors;
  const ControlTones tones = control_tones();
  const QColor       card = rail::surface_color();
  style.canvas_bg = colors.bg_primary;
  style.rail_bg = card;
  style.surface = card;
  style.surface_hover = mix_colors(card, colors.text_primary, rail::hover_plate_tone);
  style.surface_selected = mix_colors(card,
                                      colors.text_primary,
                                      rail::hover_plate_tone + rail::held_plate_tone);
  style.seam = rail::border_color();
  style.field_bg = tones.field;
  style.focus = colors.accent;
  style.flyout_bg = popup_color();
  style.flyout_border = seam_color();
  style.flyout_hover = menu_hover_color();
  style.text = colors.text_secondary;
  style.text_active = colors.text_primary;
  return style;
}

QColor favorite_category_color()
{
  const auto &color_map = HSD_CTX.node_graph_palette.category_color_map;
  const auto  it = color_map.find(node_palette::favorite_category);
  if (it != color_map.end() && it->second.isValid())
    return it->second;

  return QColor(node_palette::favorite_color_r,
                node_palette::favorite_color_g,
                node_palette::favorite_color_b);
}

void apply_favorite_nodes(const std::vector<std::string> &favorites)
{
  auto &stored = HSD_CTX.app_settings.node_editor.favorite_nodes;
  stored.clear();
  stored.reserve(favorites.size());

  for (const std::string &node_type : favorites)
    if (!node_type.empty())
      stored.push_back(node_type);

  std::sort(stored.begin(), stored.end());
  stored.erase(std::unique(stored.begin(), stored.end()), stored.end());

  NodePaletteSidebar::set_all_favorites(stored);
  NodeLibraryWidget::set_all_favorites(stored);

  // persist now so favorites survive crashes and project switches
  HSD_CTX.save_settings();
}

bool toggle_favorite_node(const std::string &node_type)
{
  if (node_type.empty())
    return false;

  const bool  is_fav = HSD_CTX.app_settings.node_editor.toggle_favorite_node(node_type);
  const auto &stored = HSD_CTX.app_settings.node_editor.favorite_nodes;

  NodePaletteSidebar::set_all_favorites(stored);
  NodeLibraryWidget::set_all_favorites(stored);

  HSD_CTX.save_settings();
  return is_fav;
}

void add_qmenu_spacer(QMenu *menu, int height)
{
  if (!menu)
    return;

  QWidgetAction *spacer = new QWidgetAction(menu);
  QLabel        *empty = new QLabel(menu);
  empty->setFixedHeight(height);
  spacer->setDefaultWidget(empty);
  menu->addAction(spacer);
}

void clear_layout(QLayout *layout)
{
  if (!layout)
    return;

  QLayoutItem *item;
  while ((item = layout->takeAt(0)))
  {
    if (QLayout *childLayout = item->layout())
    {
      clear_layout(childLayout);
      childLayout->deleteLater();
    }

    if (QWidget *w = item->widget())
    {
      w->hide();
      w->setParent(nullptr);
      w->deleteLater();
    }

    // QLayoutItem is not a QObject => safe to delete immediately
    delete item;
  }
}

int float_to_slider_pos(float v, float min, float max, int slider_steps)
{
  return (int)((v - min) / (max - min) * (float)slider_steps);
}

int get_column_count(QGridLayout *layout)
{
  int max_col = -1;

  for (int i = 0; i < layout->count(); ++i)
  {
    int row, col, row_span, col_span;
    layout->getItemPosition(i, &row, &col, &row_span, &col_span);

    int last_col = col + col_span - 1;
    if (last_col > max_col)
      max_col = last_col;
  }

  return max_col + 1; // +1 because columns are 0-based
}

int get_row_count(QGridLayout *layout)
{
  int max_row = -1;

  for (int i = 0; i < layout->count(); ++i)
  {
    int row, col, row_span, col_span;
    layout->getItemPosition(i, &row, &col, &row_span, &col_span);

    int last_row = row + row_span - 1;
    if (last_row > max_row)
      max_row = last_row;
  }

  return max_row + 1; // +1 because rows are 0-based
}

void resize_font(QWidget *widget, int relative_size_modification)
{
  QFont font = widget->font();
  font.setPointSize(font.pointSize() + relative_size_modification);
  widget->setFont(font);
}

bool save_heightmap(const QImage                &src,
                    const std::filesystem::path &path,
                    float                        aspect_ratio)
{
  // --- Crop to aspect ratio (centered) ---
  int src_w = src.width();
  int src_h = src.height();

  int crop_w = src_w;
  int crop_h = static_cast<int>(src_w / aspect_ratio);

  if (crop_h > src_h) // pillarbox case
  {
    crop_h = src_h;
    crop_w = static_cast<int>(src_h * aspect_ratio);
  }

  int offset_x = (src_w - crop_w) / 2;
  int offset_y = (src_h - crop_h) / 2;

  QImage cropped = src.copy(offset_x, offset_y, crop_w, crop_h);
  cropped.setColorSpace(QColorSpace());

  // --- Save ---
  QString qpath = QString::fromStdString(path.string());
  return cropped.save(qpath, "PNG");
}

void set_style(QWidget *widget, const std::string &style)
{
  if (!widget)
    return;

  const std::string id = ptr_as_string(widget);
  widget->setObjectName(id);
  std::string css_style = std::format("#{} > QWidget {{ {} }}", id, style);
  widget->setStyleSheet(css_style.c_str());
}

float slider_pos_to_float(int pos, float min, float max, int slider_steps)
{
  return min + (float)pos / (float)slider_steps * (max - min);
}

} // namespace hesiod

/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <map>
#include <string>

#include <QColor>
#include <QPalette>

#include "gnodegui/graph_viewer.hpp"
#include "gnodegui/style.hpp"
#include "meta_qt/ui/theme.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/theme/oklch.hpp"
#include "hesiod/gui/theme/style_sheet.hpp"
#include "hesiod/gui/theme/theme.hpp"
#include "hesiod/gui/theme/theme_registry.hpp"
#include "hesiod/gui/widgets/graph/graph_node_widget.hpp"
#include "hesiod/gui/widgets/graph/graph_tab_strip.hpp"
#include "hesiod/gui/widgets/node_widgets/node_icons.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette_sidebar.hpp"
#include "hesiod/gui/widgets/node_widgets/node_settings_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/properties_panel_design.hpp"
#include "hesiod/gui/widgets/shell/window_chrome.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/utils.hpp"

namespace hesiod
{

namespace
{

// Tones of the stylesheet that some widgets also need in code, as
// apply_global_style() last derived them for the active theme.
struct SharedTones
{
  QColor popup;
  QColor menu_hover;
  QColor seam;
} shared_tones;

} // namespace

QColor popup_color() { return shared_tones.popup; }
QColor menu_hover_color() { return shared_tones.menu_hover; }
QColor seam_color() { return shared_tones.seam; }

void apply_global_style(QApplication &app)
{
  Logger::log()->trace("apply_global_style");

  AppContext &ctx = HSD_CTX;

  // Resolve theme from registry based on theme_name
  std::string theme_name = ctx.app_settings.interface.theme_name;
  if (!ThemeRegistry::instance().has_theme(theme_name))
  {
    theme_name = "Dark";
    ctx.app_settings.interface.theme_name = theme_name;
  }

  ThemeDefinition active_theme = ThemeRegistry::instance().get_theme(theme_name);
  ctx.app_settings.colors = active_theme.derive_app_colors();
  ctx.app_settings.node_palette = active_theme.derive_node_palette_palette();

  std::string style_sheet =
#include "hesiod/gui/styles/darkstyle.css"
      ;

  const auto &colors = ctx.app_settings.colors;

  // Tones the stylesheet names but the theme does not store: each is a fixed
  // perceptual step from the pane surface. In a light theme the steps run the
  // other way, so a well is still "set in" and a popup still "lifted".
  const double sign = active_theme.is_dark ? 1.0 : -0.8;
  auto         tone = [&](double delta)
  { return oklch::shifted(colors.bg_primary, sign * delta); };

  const QColor well = tone(-0.048);
  const QColor popup = tone(0.068);
  const QColor menu_hover = oklch::mix(popup, colors.text_primary, 0.085);
  const QColor seam = tone(0.028);
  const QColor accent_hover = oklch::shifted(colors.accent, sign * 0.045);

  const QColor on_accent = on_accent_color();

  shared_tones = {popup, menu_hover, seam};

  std::map<std::string, QColor> place_holders = {
      {"COLOR_BG_DEEP", colors.bg_deep},
      {"COLOR_BG_PRIMARY", colors.bg_primary},
      {"COLOR_BG_SECONDARY", colors.bg_secondary},
      {"COLOR_TEXT_PRIMARY", colors.text_primary},
      {"COLOR_TEXT_SECONDARY", colors.text_secondary},
      {"COLOR_TEXT_DISABLED", colors.text_disabled},
      {"COLOR_ACCENT", colors.accent},
      {"COLOR_BW_ACCENT", colors.accent_bw},
      {"COLOR_BORDER", colors.border},
      {"COLOR_HOVER", colors.hover},
      {"COLOR_PRESSED", colors.pressed},
      {"COLOR_SEPARATOR", colors.separator},
      // surfaces
      {"COLOR_WELL", well},
      {"COLOR_POPUP", popup},
      {"COLOR_LIFT", oklch::mix(colors.bg_secondary, colors.text_primary, 0.055)},
      {"COLOR_SUNK", oklch::mix(colors.bg_secondary, colors.bg_primary, 0.75)},
      {"COLOR_MENU_HOVER", menu_hover},
      // lines
      {"COLOR_RIM", oklch::mix(tone(-0.075), well, 0.45)},
      {"COLOR_SEAM", seam},
      {"COLOR_SOFT_BORDER", tone(0.082)},
      {"COLOR_PANEL_BORDER", panel_border_color()},
      // scrollbars
      {"COLOR_THUMB", tone(0.100)},
      {"COLOR_GRIP", tone(0.170)},
      // accent
      {"COLOR_ON_ACCENT", on_accent},
      {"COLOR_HOVER_ACCENT", accent_hover},
      {"COLOR_MUTED_ACCENT", oklch::mix(colors.bg_primary, colors.accent, 0.30)},
      {"COLOR_DANGER", colors.warning},
      {"COLOR_PANEL_HOVER", oklch::mix(colors.bg_deep, colors.bg_primary, 0.6)}};

  // render_stylesheet() replaces the longest names first, so a placeholder
  // that starts like another one (COLOR_HOVER, COLOR_HOVER_ACCENT) is safe
  std::map<std::string, std::string> paths;
  if (ctx.app_settings.icons.icon_paths.contains("check"))
    paths["ICON_CHECK_PATH"] = ctx.app_settings.icons.icon_paths.at("check");
  if (ctx.app_settings.icons.icon_paths.contains("chevron_down"))
    paths["ICON_CHEVRON_PATH"] = ctx.app_settings.icons.icon_paths.at("chevron_down");

  const QString rendered = render_stylesheet(style_sheet, paths, place_holders);

  // The theme has to reach the palette as well as the stylesheet: custom-painted
  // widgets (the MetaUI sliders, range bars and canvases) query QPalette
  // directly, and a stylesheet `color:` rule only ever reaches widgets that Qt
  // itself draws. Left to the platform palette they paint near-black text on the
  // dark background and use the system accent instead of ours. This is the
  // palette-side counterpart of the qsx::Config block below.
  {
    QPalette pal = app.palette();

    pal.setColor(QPalette::Window, colors.bg_primary);
    pal.setColor(QPalette::WindowText, colors.text_primary);
    pal.setColor(QPalette::Base, colors.bg_secondary);
    pal.setColor(QPalette::AlternateBase, colors.bg_primary);
    pal.setColor(QPalette::Text, colors.text_primary);
    pal.setColor(QPalette::PlaceholderText, colors.text_secondary);
    pal.setColor(QPalette::Button, colors.bg_secondary);
    pal.setColor(QPalette::ButtonText, colors.text_primary);
    pal.setColor(QPalette::BrightText, colors.text_primary);
    pal.setColor(QPalette::Highlight, colors.accent);
    pal.setColor(QPalette::HighlightedText, on_accent);
    pal.setColor(QPalette::ToolTipBase, popup);
    pal.setColor(QPalette::ToolTipText, colors.text_primary);
    pal.setColor(QPalette::Mid, colors.border);
    pal.setColor(QPalette::Dark, colors.bg_deep);
    pal.setColor(QPalette::Light, colors.hover);

    for (const auto role : {QPalette::Text,
                            QPalette::WindowText,
                            QPalette::ButtonText,
                            QPalette::HighlightedText})
      pal.setColor(QPalette::Disabled, role, colors.text_disabled);

    app.setPalette(pal);

    // Update MetaUI theme registry so Theme::from_palette() picks up the new palette
    meta::qt::ThemeRegistry::instance().update_palette_theme(pal);
  }

  app.setStyleSheet(rendered);

  // re-tint icons to match the (now loaded) palette text color
  ctx.app_settings.icons.apply_text_color(ctx.app_settings.colors.text_primary);

  // update title bars and menu bars
  for (QWidget *top : QApplication::topLevelWidgets())
  {
    for (TitleBar *bar : top->findChildren<TitleBar *>())
      bar->update_style();
  }

  // update node settings widgets
  NodeSettingsWidget::restyle_all();

  // update node palette sidebars
  NodePaletteSidebar::restyle_all(current_node_palette_palette());

  // synchronize graph viewer and node styles
  apply_graph_style();

  // update all active graph viewers (including GraphManagerWidget) and tab strips
  for (QWidget *top : QApplication::topLevelWidgets())
  {
    for (gngui::GraphViewer *gv : top->findChildren<gngui::GraphViewer *>())
      gv->update_style();

    for (GraphTabStrip *strip : top->findChildren<GraphTabStrip *>())
      strip->update();
  }
}

void apply_graph_style()
{
  Logger::log()->trace("apply_graph_style");

  AppContext   &ctx = HSD_CTX;
  gngui::Style *p_style = gngui::Style::get_style().get();

  // the nodes and the node picker draw the node icons ahead of a caption or a
  // row; without a glyph for a name they keep their own fallback
  p_style->icon_painter = [](QPainter          *painter,
                             const QRectF      &box,
                             const QColor      &color,
                             const std::string &name)
  {
    return painter && paint_node_icon(*painter, box, color, QString::fromStdString(name));
  };

  p_style->viewer.add_toolbar = false;
  p_style->viewer.add_new_icon = false;
  p_style->viewer.add_load_save_icons = false;
  p_style->viewer.add_group = ctx.app_settings.node_editor.enable_node_groups;
  p_style->node.color_port_data = ctx.node_graph_palette.data_color_map;
  p_style->node.color_category = ctx.node_graph_palette.category_color_map;
  p_style->node.port_radius = ctx.app_settings.node_editor.port_radius;
  p_style->node.show_compute_time = ctx.app_settings.node_editor.show_compute_time;

  ThemeDefinition active_theme = ThemeRegistry::instance().get_theme(
      ctx.app_settings.interface.theme_name);
  p_style->viewer.color_bg = active_theme.node_editor_bg;
  p_style->viewer.disable_during_update = ctx.app_settings.node_editor
                                              .disable_during_update;

  const auto &design = properties_panel_design();
  if (design.has_own_chrome && design.theme)
  {
    const auto &theme = *design.theme;
    auto       &node = p_style->node;
    auto       &viewer = p_style->viewer;
    auto       &link = p_style->link;

    node.color_category = ctx.node_graph_palette.category_color_map;
    node.color_bg = theme.section_surface;
    node.color_bg_light = theme.section_header;

    // Node border: in dark mode use theme.hairline; in light mode ensure a crisp dark
    // border
    if (active_theme.is_dark)
    {
      node.color_border = theme.hairline;
      node.color_border_hovered = theme.field_border_hover;
    }
    else
    {
      node.color_border = QColor("#5A5D62");
      node.color_border_hovered = theme.ink_primary;
    }

    node.color_caption = theme.ink_section_title;
    node.color_icon = theme.ink_icon;
    node.color_comment = theme.ink_secondary;
    node.color_port_label = theme.ink_primary;
    node.color_selected = theme.accent;
    node.color_pinned = theme.accent;
    node.color_port_hovered = theme.accent;
    node.color_port_selected = theme.accent;
    node.color_port_data_default = theme.ink_secondary;
    node.color_port_not_selectable = theme.ink_locked;

    // In light mode, ensure data port and link colors that were pastel or near-white
    // (such as VirtualArray) have enough contrast against the light node surface and
    // editor background
    auto data_colors = ctx.node_graph_palette.data_color_map;
    if (!active_theme.is_dark)
    {
      for (auto &[_, col] : data_colors)
      {
        if (col.lightness() > 160)
        {
          col = QColor::fromHsl(col.hslHue() >= 0 ? col.hslHue() : 210,
                                std::max(60, col.hslSaturation()),
                                55);
        }
      }
    }
    node.color_port_data = data_colors;

    node.rounding_radius = theme.metrics.section_card_radius;
    node.pen_width = 1.f;
    node.pen_width_hovered = 1.f;

    // Node editor background from theme
    viewer.color_bg = active_theme.node_editor_bg;
    viewer.color_toolbar = theme.ink_icon;
    link.color_default = theme.ink_secondary;
    link.color_selected = theme.accent;
  }
}

} // namespace hesiod

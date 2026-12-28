/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#pragma once
#include <QColor>
#include <QIcon>

#include "nlohmann/json.hpp"

#include "hesiod/gui/theme/node_palette_palette.hpp"

#define HSD_ICON(name)                                                                   \
  static_cast<hesiod::HesiodApplication *>(QCoreApplication::instance())                 \
      ->get_context()                                                                    \
      .app_settings.icons.get(name)

namespace hesiod
{

struct AppSettings
{
  AppSettings() = default;

  // --- Serialization

  void           json_from(nlohmann::json const &json);
  nlohmann::json json_to() const;

  // --- Data

  struct Model
  {
  } model;

  struct Colors
  {
    QColor bg_deep{"#191919"};
    QColor bg_primary{"#2B2B2B"};
    QColor bg_secondary{"#4B4B4B"};
    QColor text_primary{"#F4F4F5"};
    QColor text_secondary{"#949495"};
    QColor text_disabled{"#3C3C3C"};
    QColor accent{"#5E81AC"};
    QColor accent_bw{"#FFFFFF"};
    QColor border{"#5B5B5B"};
    QColor hover{"#8B8B8B"};
    QColor pressed{"#ABABAB"};
    QColor separator{"#ABABAB"};
    QColor building{"#FFB86C"}; // a graph being updated
    QColor warning{"#FF5555"};  // e.g. a graph left partly up to date
  } colors;

  struct Icons
  {
    explicit Icons();
    QIcon get(const std::string &name) const;

    // Re-render icons, swapping the baked foreground color (#F4F4F5) for
    // `color` so the icons follow the active palette. Call after the user
    // settings (colors) have been loaded; multi-color icons (accent, black)
    // are preserved.
    void apply_text_color(const QColor &color);

    std::map<std::string, QIcon>       icons_map;  // name -> (tinted) icon
    std::map<std::string, std::string> icon_paths; // name -> absolute .svg path
  } icons;

  struct Global
  {
    int         omp_num_threads = -1; // let CLWrapper decides
    std::string icon_path = "data/hesiod_icon.png";
    // empty = start with a blank project; set to a .hsd path to load that
    // file at startup instead
    std::string default_startup_project_file = "";
    std::string quick_start_html_file = "data/quick_start.html";
    std::string node_documentation_path = "data/node_documentation.json";
    std::string git_version_file = "data/git_version.txt";
    std::string ready_made_path = "data/bootstraps";
    bool        save_backup_file = true;
    // crash-recovery snapshots of the live project (see AutosaveManager);
    // interval in seconds; 0 disables the timer (config file only — the
    // settings window offers 10..3600)
    bool        enable_autosave = true;
    int         autosave_interval_s = 120;
    std::string online_help_url = "https://hesioddoc.readthedocs.io/en/latest/";

    // recently opened/saved project files, most recent first
    std::vector<std::string> recent_files = {};
    int                      max_recent_files = 10;
  } global;

  struct Interface
  {
    bool enable_data_preview_in_node_body = true;
    bool enable_texture_downloader = true;
    bool enable_heightmapper_widget = true;
    bool enable_tool_tips = true;
    bool enable_example_selector_at_startup = true;

    // Theme name (e.g. "Dark", "Light", or any custom theme in ~/.config/hesiod/themes)
    std::string theme_name = "Dark";

    // Node properties panel look. Both are names resolved at runtime, not
    // enums, so registering a new design or colourway does not mean editing
    // this struct.
    //
    // "industrial" and "stock" are peer designs, so selecting "stock" gives
    // the unmodified Qt look -- that is how the two are A/B compared without a
    // rebuild. A widget type "industrial" does not cover yet resolves through
    // stock via the design's fallback chain. An unregistered name falls back
    // to stock with a warning rather than drawing an empty panel.
    //
    // Applied at panel construction. Changing either takes effect on restart --
    // see meta_qt/ui/theme.hpp for why live re-theming is deliberately not
    // supported yet.
    // "palette" derives every colour from the application palette, so the
    // panel follows the app's colour scheme rather than imposing its own.
    // "industrial-dark" pins the reference colourway instead.
    std::string properties_panel_design = "industrial";
    std::string properties_panel_theme = "palette";

    // Application-wide interface scale. Handed to Qt as QT_SCALE_FACTOR before
    // QApplication exists, so it multiplies into the per-monitor DPI factor
    // instead of fighting it, and every logical metric follows. Applied at
    // startup only -- see ui_scale.hpp for why, and for the validation rules.
    double ui_scale = 1.0;

    // Gaea-style category rail with hierarchical flyouts instead of the dense
    // library tree. Off by default: the tree is the shipped sidebar and this is
    // an alternative, not a replacement.
    bool enable_node_palette_sidebar = true;

    // Interface motion (rail cross-fades, menu/tooltip effects, tree expand
    // animation). Turning it off settles running animations immediately.
    bool enable_ui_animations = true;

    // colours confirmed in the colour picker, most recent first (#AARRGGBB)
    std::vector<std::string> recent_colors = {};
  } interface;

  /// Look of the node palette sidebar. Only read when it is enabled.
  NodePalettePalette node_palette;

  struct NodeEditor
  {
    std::string gpu_device_name = ""; // let CLWrapper decides
    int         default_resolution = 1024;
    // New Brush nodes only. Saved paintings retain their stored shape.
    int         brush_storage_resolution = 512;
    bool        open_projects_at_1k = false; // cap graphs above 1024 on load
    int         default_tiling = 4;
    float       default_overlap = 0.5f;
    int         preview_w = 128;
    int         preview_h = 128;
    std::string doc_path = "data/node_documentation.json";
    float       position_delta_when_duplicating_node = 200.f;
    float       auto_layout_dx = 256.f;
    float       auto_layout_dy = 384.f;
    bool        show_node_library_pan = true;
    bool        node_library_compact = false; // folded to its glyphs
    bool        show_node_settings_pan = true;
    int         node_settings_panel_width = 500;
    bool        show_node_toolbar_in_settings_pan = true;
    bool        show_viewer = true;
    int         max_bake_resolution = 8192 * 4;
    bool        disable_during_update = false;
    bool        enable_node_groups = true;
    bool        live_update = false;
    bool merge_node_attribute_undo = false; // merge consecutive undo commands on the same
                                            // node
    bool  async_update = true;       // compute in the background, see gnode::GraphWorker
    bool  show_compute_time = true;  // on each node, see Style::Node
    bool  show_build_border = false; // around the editor while it updates
    float port_radius = 7.f;
    std::vector<std::string> favorite_nodes = {};

    bool is_favorite_node(const std::string &node_type) const;
    bool add_favorite_node(const std::string &node_type);
    bool remove_favorite_node(const std::string &node_type);
    bool toggle_favorite_node(const std::string &node_type);
  } node_editor;

  struct Viewer
  {
    int  width = 512;
    int  height = 512;
    bool add_heighmap_skirt = true;
    int  mesh_resolution = 1024; // 3D view mesh, vertices per side at most (0: full)
    int  toolbar_scale = 100;    // viewport toolbar size, percent
  } viewer;

  // Everything that talks to the website, see UpdateService and CrashReports
  struct Online
  {
    bool check_for_updates = true;

    // "Automatic" follows the kind of build this is; "Stable" or "Dev"
    std::string update_channel = "Automatic";

    // "Don't show this message again for this version": the version it was said of
    std::string skipped_version;

    // "Ask" after a crash, "Always" send or "Never"
    std::string crash_reports = "Ask";

    bool show_discord_button = true; // in the title bar
  } online;

  struct Window // main window
  {
    struct WindowGeometry
    {
      int x = -1;
      int y = -1;
      int w = 1024;
      int h = 768;
    };

    WindowGeometry geom_main;
    WindowGeometry geom_graph_manager;
    WindowGeometry geom_heightmapper;
    WindowGeometry geom_node_inspector;

    int progress_bar_width = 200;

    bool show_graph_manager_widget = false;
    bool show_texture_downloader_widget = false;
    bool show_heightmapper_widget = false;
    bool show_node_inspector = false;
  } window;
};

} // namespace hesiod

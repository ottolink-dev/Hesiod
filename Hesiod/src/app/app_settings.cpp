/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>

#include <QBuffer>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QPixmap>

#include "highmap/opencl/gpu_opencl.hpp"

#include "hesiod/app/app_settings.hpp"
#include "hesiod/app/ui_scale.hpp"
#include "hesiod/gui/theme/theme.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/utils.hpp"

namespace hesiod
{

AppSettings::Icons::Icons()
{
  Logger::log()->trace("AppSettings::Icons::Icons");

  // populate icons
  std::string path = "data/icons";
  QDir        dir(path.c_str());
  if (!dir.exists())
  {
    Logger::log()->error("AppSettings::Icons::Icons: directory does not exist: {}", path);
    return;
  }

  // Filter for .svg files
  QStringList filters;
  filters << "*.svg";
  QFileInfoList file_list = dir.entryInfoList(filters,
                                              QDir::Files | QDir::NoDotAndDotDot);

  for (const QFileInfo &file_info : file_list)
  {
    QString fileName = file_info.baseName(); // name without extension

    // keep the source path so icons can be re-tinted once the palette is
    // loaded (see apply_text_color); load an untinted icon for now
    this->icon_paths[fileName.toStdString()] = file_info.absoluteFilePath().toStdString();
    this->icons_map[fileName.toStdString()] = QIcon(file_info.absoluteFilePath());
  }
}

void AppSettings::Icons::apply_text_color(const QColor &color)
{
  Logger::log()->trace("AppSettings::Icons::apply_text_color: {}",
                       color.name().toStdString());

  // The icon SVGs bake in the dark-theme foreground (#F4F4F5). Swap it for
  // the active text color so the icons follow the palette; other colors
  // (accent #5E81AC, black, ...) are left untouched.
  const QByteArray target = color.name().toUtf8();

  for (const auto &[name, path] : this->icon_paths)
  {
    QFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::ReadOnly))
      continue;

    QByteArray data = file.readAll();
    file.close();

    data.replace("#F4F4F5", target);
    data.replace("#f4f4f5", target);

    QBuffer      buffer(&data);
    QImageReader reader(&buffer, "svg");
    reader.setScaledSize(QSize(64, 64)); // render crisp, let Qt downscale
    const QImage image = reader.read();
    if (image.isNull())
      continue; // svg image plugin missing or unreadable; keep default icon

    this->icons_map[name] = QIcon(QPixmap::fromImage(image));
  }
}

QIcon AppSettings::Icons::get(const std::string &name) const
{
  if (!this->icons_map.contains(name))
  {
    Logger::log()->error("AppSettings::Icons::get: unknown icon: {}", name);
    return QIcon();
  }
  else
  {
    return this->icons_map.at(name);
  }
}

void AppSettings::json_from(nlohmann::json const &json)
{
  Logger::log()->trace("AppSettings::json_from");

  json_safe_get(json, "global.omp_num_threads", global.omp_num_threads);
  json_safe_get(json, "global.icon_path", global.icon_path);
  json_safe_get(json,
                "global.default_startup_project_file",
                global.default_startup_project_file);
  // configs written before the blank-startup change persisted the old
  // compiled default on every exit; those users expect the new blank
  // startup, not a pinned default file
  if (global.default_startup_project_file == "data/default.hsd")
    global.default_startup_project_file = "";
  json_safe_get(json, "global.save_backup_file", global.save_backup_file);
  json_safe_get(json, "global.enable_autosave", global.enable_autosave);
  json_safe_get(json, "global.autosave_interval_s", global.autosave_interval_s);
  json_safe_get(json, "global.recent_files", global.recent_files);
  json_safe_get(json, "global.max_recent_files", global.max_recent_files);

  json_safe_get(json,
                "interface.enable_data_preview_in_node_body",
                interface.enable_data_preview_in_node_body);
  json_safe_get(json,
                "interface.enable_texture_downloader",
                interface.enable_texture_downloader);
  json_safe_get(json,
                "interface.enable_heightmapper_widget",
                interface.enable_heightmapper_widget);
  json_safe_get(json, "interface.enable_tool_tips", interface.enable_tool_tips);
  json_safe_get(json,
                "interface.enable_example_selector_at_startup",
                interface.enable_example_selector_at_startup);
  json_safe_get(json, "interface.theme_name", interface.theme_name);
  json_safe_get(json,
                "interface.properties_panel_design",
                interface.properties_panel_design);
  json_safe_get(json,
                "interface.properties_panel_theme",
                interface.properties_panel_theme);
  json_safe_get(json,
                "interface.enable_node_palette_sidebar",
                interface.enable_node_palette_sidebar);
  json_safe_get(json, "interface.enable_ui_animations", interface.enable_ui_animations);
  json_safe_get(json, "interface.recent_colors", interface.recent_colors);

  // The interface scale is the one setting a bad value makes the application
  // unusable with, so it is read by hand rather than through json_safe_get: a
  // string, an object or a NaN here has to degrade to 100%, not throw out of
  // the whole settings load.
  {
    interface.ui_scale = ui_scale::kDefault;

    if (json.contains("interface.ui_scale"))
    {
      const nlohmann::json &entry = json.at("interface.ui_scale");

      if (entry.is_number())
      {
        bool clean = false;
        interface.ui_scale = ui_scale::sanitize(entry.get<double>(), &clean);

        if (!clean)
          Logger::log()->warn("AppSettings: interface.ui_scale {} is outside the "
                              "supported [{}, {}] range, using {}",
                              entry.dump(),
                              ui_scale::kMin,
                              ui_scale::kMax,
                              interface.ui_scale);
      }
      else
      {
        Logger::log()->error("AppSettings: interface.ui_scale is not a number ({}), "
                             "using {}",
                             entry.type_name(),
                             ui_scale::kDefault);
      }
    }
  }

  // node palette look; every entry is optional so an older config keeps the
  // compiled defaults instead of a half-populated style
  {
    auto get_metric = [&json](const std::string &key, int &value, int lo, int hi)
    {
      if (json.contains(key) && json.at(key).is_number())
        value = std::clamp(json.at(key).get<int>(), lo, hi);
    };

    get_metric("node_palette.button_height", node_palette.button_height, 20, 120);
    get_metric("node_palette.button_spacing", node_palette.button_spacing, 0, 40);
    get_metric("node_palette.rail_padding", node_palette.rail_padding, 0, 40);
    get_metric("node_palette.icon_size", node_palette.icon_size, 8, 64);
    get_metric("node_palette.corner_radius", node_palette.corner_radius, 0, 24);
    get_metric("node_palette.flyout_row_height", node_palette.flyout_row_height, 14, 80);
    get_metric("node_palette.flyout_padding", node_palette.flyout_padding, 0, 24);
    get_metric("node_palette.animation_ms", node_palette.animation_ms, 0, 1000);

    // A config written before the rail moved into the graph editor carries the
    // old compiled defaults (tall, widely spaced rows). Those were never a
    // choice, so they follow the new defaults; other values were set by hand
    // and are kept.
    if (node_palette.button_height == 40 && node_palette.button_spacing == 6 &&
        node_palette.icon_size == 22)
    {
      const NodePalettePalette fresh;
      node_palette.button_height = fresh.button_height;
      node_palette.button_spacing = fresh.button_spacing;
      node_palette.icon_size = fresh.icon_size;
    }

    if (json.contains("node_palette.accent_strength") &&
        json.at("node_palette.accent_strength").is_number())
    {
      const double value = json.at("node_palette.accent_strength").get<double>();
      node_palette.accent_strength = std::isfinite(value) ? std::clamp(value, 0.0, 1.0)
                                                          : 1.0;
    }
  }

  // OpenCL device
  {
    json_safe_get(json, "node_editor.gpu_device_name", node_editor.gpu_device_name);

    // if it's empty, let the one choosed by default by the OpenCL
    // wrapper
    if (!node_editor.gpu_device_name.empty())
    {
      auto cl_device_map = clwrapper::DeviceManager::get_instance()
                               .get_available_devices();

      for (auto &[device_id, device_name] : cl_device_map)
      {
        if (device_name == node_editor.gpu_device_name)
        {
          if (clwrapper::DeviceManager::get_instance().set_device(device_id))
            clwrapper::KernelManager::get_instance().build_program();
          else
            Logger::log()->error("OpenCL device selection failed");
        }
      }
    }
  }

  json_safe_get(json, "node_editor.default_resolution", node_editor.default_resolution);
  json_safe_get(json,
                "node_editor.brush_storage_resolution",
                node_editor.brush_storage_resolution);
  if (node_editor.brush_storage_resolution < 128 ||
      node_editor.brush_storage_resolution > 4096)
    node_editor.brush_storage_resolution = 512;
  json_safe_get(json, "node_editor.open_projects_at_1k", node_editor.open_projects_at_1k);
  json_safe_get(json, "node_editor.default_tiling", node_editor.default_tiling);
  json_safe_get(json, "node_editor.default_overlap", node_editor.default_overlap);
  json_safe_get(json, "node_editor.preview_w", node_editor.preview_w);
  json_safe_get(json, "node_editor.preview_h", node_editor.preview_h);
  json_safe_get<std::string>(json, "node_editor.doc_path", node_editor.doc_path);
  json_safe_get(json,
                "node_editor.position_delta_when_duplicating_node",
                node_editor.position_delta_when_duplicating_node);
  json_safe_get(json, "node_editor.auto_layout_dx", node_editor.auto_layout_dx);
  json_safe_get(json, "node_editor.auto_layout_dy", node_editor.auto_layout_dy);
  json_safe_get(json,
                "node_editor.show_node_library_pan",
                node_editor.show_node_library_pan);
  json_safe_get(json,
                "node_editor.show_node_settings_pan",
                node_editor.show_node_settings_pan);
  json_safe_get(json,
                "node_editor.node_library_compact",
                node_editor.node_library_compact);
  json_safe_get(json,
                "node_editor.node_settings_panel_width",
                node_editor.node_settings_panel_width);
  json_safe_get(json,
                "node_editor.node_settings_pan_width",
                node_editor.node_settings_panel_width);
  json_safe_get(json,
                "node_editor.show_node_toolbar_in_settings_pan",
                node_editor.show_node_toolbar_in_settings_pan);
  json_safe_get(json, "node_editor.show_viewer", node_editor.show_viewer);
  json_safe_get(json,
                "node_editor.disable_during_update",
                node_editor.disable_during_update);
  json_safe_get(json, "node_editor.enable_node_groups", node_editor.enable_node_groups);
  json_safe_get(json, "node_editor.live_update", node_editor.live_update);
  json_safe_get(json,
                "node_editor.merge_node_attribute_undo",
                node_editor.merge_node_attribute_undo);
  json_safe_get(json, "node_editor.async_update", node_editor.async_update);
  json_safe_get(json, "node_editor.show_compute_time", node_editor.show_compute_time);
  json_safe_get(json, "node_editor.show_build_border", node_editor.show_build_border);
  json_safe_get(json, "node_editor.port_radius", node_editor.port_radius);

  // favorite nodes: optional so older configs stay silent, and read by hand
  // so a malformed entry degrades cleanly instead of aborting settings load
  {
    node_editor.favorite_nodes.clear();

    if (json.contains("node_editor.favorite_nodes"))
    {
      const nlohmann::json &entry = json.at("node_editor.favorite_nodes");

      if (entry.is_array())
      {
        for (const auto &item : entry)
        {
          if (item.is_string())
          {
            const std::string node_type = item.get<std::string>();
            if (!node_type.empty())
              node_editor.favorite_nodes.push_back(node_type);
          }
        }

        std::sort(node_editor.favorite_nodes.begin(), node_editor.favorite_nodes.end());
        node_editor.favorite_nodes.erase(std::unique(node_editor.favorite_nodes.begin(),
                                                     node_editor.favorite_nodes.end()),
                                         node_editor.favorite_nodes.end());
      }
      else
      {
        Logger::log()->warn("AppSettings: node_editor.favorite_nodes is not an array "
                            "({}), ignoring",
                            entry.type_name());
      }
    }
  }

  json_safe_get(json, "viewer.width", viewer.width);
  json_safe_get(json, "viewer.height", viewer.height);
  json_safe_get(json, "viewer.add_heighmap_skirt", viewer.add_heighmap_skirt);
  json_safe_get(json, "viewer.mesh_resolution", viewer.mesh_resolution);
  json_safe_get(json, "viewer.toolbar_scale", viewer.toolbar_scale);

  json_safe_get(json, "online.check_for_updates", online.check_for_updates);
  json_safe_get(json, "online.update_channel", online.update_channel);
  json_safe_get(json, "online.skipped_version", online.skipped_version);
  json_safe_get(json, "online.crash_reports", online.crash_reports);
  json_safe_get(json, "online.show_discord_button", online.show_discord_button);

  // window
  {
    json_safe_get(json, "window.geom_main.x", window.geom_main.x);
    json_safe_get(json, "window.geom_main.y", window.geom_main.y);
    json_safe_get(json, "window.geom_main.w", window.geom_main.w);
    json_safe_get(json, "window.geom_main.h", window.geom_main.h);
    json_safe_get(json, "window.progress_bar_width", window.progress_bar_width);
    json_safe_get(json, "window.geom_graph_manager.x", window.geom_graph_manager.x);
    json_safe_get(json, "window.geom_graph_manager.y", window.geom_graph_manager.y);
    json_safe_get(json, "window.geom_graph_manager.w", window.geom_graph_manager.w);
    json_safe_get(json, "window.geom_graph_manager.h", window.geom_graph_manager.h);
    json_safe_get(json, "window.geom_heightmapper.x", window.geom_heightmapper.x);
    json_safe_get(json, "window.geom_heightmapper.y", window.geom_heightmapper.y);
    json_safe_get(json, "window.geom_heightmapper.w", window.geom_heightmapper.w);
    json_safe_get(json, "window.geom_heightmapper.h", window.geom_heightmapper.h);
    json_safe_get(json, "window.geom_node_inspector.x", window.geom_node_inspector.x);
    json_safe_get(json, "window.geom_node_inspector.y", window.geom_node_inspector.y);
    json_safe_get(json, "window.geom_node_inspector.w", window.geom_node_inspector.w);
    json_safe_get(json, "window.geom_node_inspector.h", window.geom_node_inspector.h);
  }
}

nlohmann::json AppSettings::json_to() const
{
  Logger::log()->trace("AppSettings::json_to");

  nlohmann::json json;

  json["global.omp_num_threads"] = global.omp_num_threads;
  json["global.icon_path"] = global.icon_path;
  json["global.default_startup_project_file"] = global.default_startup_project_file;
  json["global.save_backup_file"] = global.save_backup_file;
  json["global.enable_autosave"] = global.enable_autosave;
  json["global.autosave_interval_s"] = global.autosave_interval_s;
  json["global.recent_files"] = global.recent_files;
  json["global.max_recent_files"] = global.max_recent_files;

  json["interface.enable_data_preview_in_node_body"] =
      interface.enable_data_preview_in_node_body;
  json["interface.enable_texture_downloader"] = interface.enable_texture_downloader;
  json["interface.enable_heightmapper_widget"] = interface.enable_heightmapper_widget;
  json["interface.enable_tool_tips"] = interface.enable_tool_tips;
  json["interface.enable_example_selector_at_startup"] =
      interface.enable_example_selector_at_startup;
  json["interface.theme_name"] = interface.theme_name;
  json["interface.properties_panel_design"] = interface.properties_panel_design;
  json["interface.properties_panel_theme"] = interface.properties_panel_theme;
  json["interface.ui_scale"] = ui_scale::sanitize(interface.ui_scale);
  json["interface.enable_node_palette_sidebar"] = interface.enable_node_palette_sidebar;
  json["interface.enable_ui_animations"] = interface.enable_ui_animations;
  json["interface.recent_colors"] = interface.recent_colors;

  json["node_palette.button_height"] = node_palette.button_height;
  json["node_palette.button_spacing"] = node_palette.button_spacing;
  json["node_palette.rail_padding"] = node_palette.rail_padding;
  json["node_palette.icon_size"] = node_palette.icon_size;
  json["node_palette.corner_radius"] = node_palette.corner_radius;
  json["node_palette.flyout_row_height"] = node_palette.flyout_row_height;
  json["node_palette.flyout_padding"] = node_palette.flyout_padding;
  json["node_palette.animation_ms"] = node_palette.animation_ms;
  json["node_palette.accent_strength"] = node_palette.accent_strength;

  json["node_editor.gpu_device_name"] = node_editor.gpu_device_name;
  json["node_editor.default_resolution"] = node_editor.default_resolution;
  json["node_editor.brush_storage_resolution"] = node_editor.brush_storage_resolution;
  json["node_editor.open_projects_at_1k"] = node_editor.open_projects_at_1k;
  json["node_editor.default_tiling"] = node_editor.default_tiling;
  json["node_editor.default_overlap"] = node_editor.default_overlap;
  json["node_editor.preview_w"] = node_editor.preview_w;
  json["node_editor.preview_h"] = node_editor.preview_h;
  json["node_editor.doc_path"] = node_editor.doc_path;
  json["node_editor.position_delta_when_duplicating_node"] =
      node_editor.position_delta_when_duplicating_node;
  json["node_editor.auto_layout_dx"] = node_editor.auto_layout_dx;
  json["node_editor.auto_layout_dy"] = node_editor.auto_layout_dy;
  json["node_editor.show_node_library_pan"] = node_editor.show_node_library_pan;
  json["node_editor.show_node_settings_pan"] = node_editor.show_node_settings_pan;
  json["node_editor.node_library_compact"] = node_editor.node_library_compact;
  json["node_editor.node_settings_panel_width"] = node_editor.node_settings_panel_width;
  json["node_editor.show_node_toolbar_in_settings_pan"] =
      node_editor.show_node_toolbar_in_settings_pan;
  json["node_editor.show_viewer"] = node_editor.show_viewer;
  json["node_editor.disable_during_update"] = node_editor.disable_during_update;
  json["node_editor.enable_node_groups"] = node_editor.enable_node_groups;
  json["node_editor.live_update"] = node_editor.live_update;
  json["node_editor.merge_node_attribute_undo"] = node_editor.merge_node_attribute_undo;
  json["node_editor.async_update"] = node_editor.async_update;
  json["node_editor.show_compute_time"] = node_editor.show_compute_time;
  json["node_editor.show_build_border"] = node_editor.show_build_border;
  json["node_editor.port_radius"] = node_editor.port_radius;
  json["node_editor.favorite_nodes"] = node_editor.favorite_nodes;

  json["viewer.width"] = viewer.width;
  json["viewer.height"] = viewer.height;
  json["viewer.add_heighmap_skirt"] = viewer.add_heighmap_skirt;
  json["viewer.mesh_resolution"] = viewer.mesh_resolution;
  json["viewer.toolbar_scale"] = viewer.toolbar_scale;

  json["online.check_for_updates"] = online.check_for_updates;
  json["online.update_channel"] = online.update_channel;
  json["online.skipped_version"] = online.skipped_version;
  json["online.crash_reports"] = online.crash_reports;
  json["online.show_discord_button"] = online.show_discord_button;

  json["window.geom_main.x"] = window.geom_main.x;
  json["window.geom_main.y"] = window.geom_main.y;
  json["window.geom_main.w"] = window.geom_main.w;
  json["window.geom_main.h"] = window.geom_main.h;
  json["window.progress_bar_width"] = window.progress_bar_width;
  json["window.geom_graph_manager.x"] = window.geom_graph_manager.x;
  json["window.geom_graph_manager.y"] = window.geom_graph_manager.y;
  json["window.geom_graph_manager.w"] = window.geom_graph_manager.w;
  json["window.geom_graph_manager.h"] = window.geom_graph_manager.h;
  json["window.geom_heightmapper.x"] = window.geom_heightmapper.x;
  json["window.geom_heightmapper.y"] = window.geom_heightmapper.y;
  json["window.geom_heightmapper.w"] = window.geom_heightmapper.w;
  json["window.geom_heightmapper.h"] = window.geom_heightmapper.h;
  json["window.geom_node_inspector.x"] = window.geom_node_inspector.x;
  json["window.geom_node_inspector.y"] = window.geom_node_inspector.y;
  json["window.geom_node_inspector.w"] = window.geom_node_inspector.w;
  json["window.geom_node_inspector.h"] = window.geom_node_inspector.h;
  json["window.show_graph_manager_widget"] = window.show_graph_manager_widget;
  json["window.show_texture_downloader_widget"] = window.show_texture_downloader_widget;
  json["window.show_heightmapper_widget"] = window.show_heightmapper_widget;
  json["window.show_node_inspector"] = window.show_node_inspector;

  return json;
}

bool AppSettings::NodeEditor::is_favorite_node(const std::string &node_type) const
{
  return std::find(this->favorite_nodes.begin(), this->favorite_nodes.end(), node_type) !=
         this->favorite_nodes.end();
}

bool AppSettings::NodeEditor::add_favorite_node(const std::string &node_type)
{
  if (node_type.empty() || this->is_favorite_node(node_type))
    return false;

  this->favorite_nodes.push_back(node_type);
  std::sort(this->favorite_nodes.begin(), this->favorite_nodes.end());
  return true;
}

bool AppSettings::NodeEditor::remove_favorite_node(const std::string &node_type)
{
  const auto it = std::remove(this->favorite_nodes.begin(),
                              this->favorite_nodes.end(),
                              node_type);
  if (it == this->favorite_nodes.end())
    return false;

  this->favorite_nodes.erase(it, this->favorite_nodes.end());
  return true;
}

bool AppSettings::NodeEditor::toggle_favorite_node(const std::string &node_type)
{
  if (this->is_favorite_node(node_type))
  {
    this->remove_favorite_node(node_type);
    return false;
  }

  return this->add_favorite_node(node_type);
}

} // namespace hesiod

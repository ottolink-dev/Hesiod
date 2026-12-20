/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#pragma once
#include <QPointer>
#include <QWidget>

#include "nlohmann/json.hpp"

#include "qtd/texture_downloader.hpp"

#include "hesiod/gui/widgets/containers/heightmapper_widget.hpp"

namespace hesiod
{

// forward
class BiomeLibraryWidget;
class Project;
class GraphManagerWidget;
class GraphTabsWidget;
class NodeInspectorWidget;

// =====================================
// ProjectUI
// =====================================
class ProjectUI : public QWidget
{
  Q_OBJECT

public:
  explicit ProjectUI(QWidget *parent = nullptr);

  /// Deletes the parentless top-level windows - see the definition.
  ~ProjectUI() override;

  void           load_ui_state(const std::string &fname);
  nlohmann::json ui_state_json_to() const;

  void cleanup();
  void initialize(ProjectModel *project);
  void setup_connections();

  QWidget                *get_widget();
  BiomeLibraryWidget     *get_biome_library_widget_ref();
  GraphManagerWidget     *get_graph_manager_widget_ref();
  GraphTabsWidget        *get_graph_tabs_widget_ref();
  HeightmapperWidget     *get_heightmapper_widget_ref();
  NodeInspectorWidget    *get_node_inspector_widget_ref();
  qtd::TextureDownloader *get_texture_downloader_ref();

private:
  GraphManagerWidget              *graph_manager_widget;
  GraphTabsWidget                 *graph_tabs_widget;
  QPointer<qtd::TextureDownloader> texture_downloader;
  QPointer<HeightmapperWidget>     heightmapper_widget;
  QPointer<NodeInspectorWidget>    node_inspector_widget;
  QPointer<BiomeLibraryWidget>     biome_library_widget;
};

} // namespace hesiod

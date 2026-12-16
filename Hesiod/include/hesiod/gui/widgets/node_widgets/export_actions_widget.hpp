/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <filesystem>
#include <memory>

#include <QPointer>
#include <QWidget>

#include "hesiod/model/nodes/base_node.hpp"

class QComboBox;
class QLabel;

namespace hesiod
{

class GraphNode;
class GraphNodeWidget;

// Run an export node once, whatever its auto export setting, and tell the user
// in the status bar what was written where (or that nothing was).
void export_node_now(std::weak_ptr<BaseNode> model);

// The file an export node writes, its folder resolved the way the export does.
std::filesystem::path export_node_target(const BaseNode &node);

// The card at the top of an export node's settings: export now, open the
// folder, see where the file goes and pick the resolution it is written at.
// The resolution is the graph's own: there is one per graph, and an export
// writes whatever the graph computed.
class ExportActionsWidget : public QWidget
{
public:
  ExportActionsWidget(std::weak_ptr<GraphNode>  p_graph_node,
                      const std::string        &node_id,
                      QPointer<GraphNodeWidget> p_gnw,
                      QWidget                  *parent = nullptr);

  void refresh(); // target and resolution, from the model

protected:
  void resizeEvent(QResizeEvent *event) override;

private:
  BaseNode *node() const;
  void      on_resolution_activated(int index);
  void      update_target_text();

  std::weak_ptr<GraphNode>  p_graph_node;
  std::string               node_id;
  QPointer<GraphNodeWidget> p_gnw;

  QLabel    *target_label = nullptr;
  QComboBox *resolution_combo = nullptr;
  QString    target_path;

  gnode::EventConnection post_update_conn;
};

} // namespace hesiod

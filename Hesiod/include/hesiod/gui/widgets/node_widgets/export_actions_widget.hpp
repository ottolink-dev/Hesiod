/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <functional>
#include <memory>
#include <string>

#include <QWidget>

#include <glm/vec2.hpp>

#include "meta_qt/ui/control.hpp"

namespace hesiod
{

class BaseNode;

/// Run an export node once, whatever its auto export setting, and tell the user
/// in the status bar what was written where (or why nothing was).
void export_node_now(BaseNode &node);

/** @brief What an export node does, at the head of its properties.
 *
 * Export now, open the folder, see where the files go and pick the resolution
 * they are written at.
 *
 * None of this is an attribute of the node: exporting is an action, and the
 * resolution is the graph's own, there is one per graph and an export writes
 * whatever the graph computed. So it sits beside the Meta rows the way
 * PostProcessDock does. It is drawn with the panel's design and theme, owns no
 * model state, and is brought in line by the host through sync_from_model().
 * It never edits the node; a new resolution is handed to the host.
 */
class ExportActionsWidget : public QWidget
{
  Q_OBJECT

public:
  /// Returns the node the widget acts on, or nullptr once it is gone.
  using NodeResolver = std::function<BaseNode *()>;

  /**
   * @param design      Meta design the resolution row is built with.
   * @param row_context Its theme also draws the widget.
   * @param as_card     Draw on a section card, for designs that have them.
   */
  ExportActionsWidget(NodeResolver                resolver,
                      const std::string          &design,
                      const meta::qt::RowContext &row_context,
                      bool                        as_card,
                      QWidget                    *parent = nullptr);
  ~ExportActionsWidget() override;

  /// True when the node exports, i.e. has an auto export attribute.
  static bool is_needed(const BaseNode &node);

  /// Bring the folder and the resolution in line with the model.
  void sync_from_model();

signals:
  /// Another resolution was picked for the graph.
  void resolution_picked(const glm::ivec2 &shape);

  /// A size above the graph's was asked for, for the export only.
  void bake_requested();

protected:
  void paintEvent(QPaintEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

} // namespace hesiod

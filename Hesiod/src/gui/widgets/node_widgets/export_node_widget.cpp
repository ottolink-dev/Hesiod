/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <QLabel>
#include <QPushButton>

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/graph/data_preview.hpp"
#include "hesiod/gui/widgets/graph/graph_node_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/export_actions_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/node_widget.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"
#include "hesiod/logger.hpp"

namespace hesiod
{

ExportNodeWidget::ExportNodeWidget(std::weak_ptr<BaseNode>   model,
                                   QPointer<GraphNodeWidget> p_gnw,
                                   const std::string        &msg,
                                   QWidget                  *parent)
    : NodeWidget(model, p_gnw, msg, parent)
{
  Logger::log()->trace("ExportNodeWidget::ExportNodeWidget");

  // add export button
  QPushButton *button = new QPushButton(HSD_ICON("export"), "Export", this);
  button->setToolTip("Write the file now. Where it goes and the resolution are in the "
                     "node's settings.");
  this->layout->addWidget(button);

  this->connect(button,
                &QPushButton::clicked,
                [this]()
                {
                  if (auto m = this->model.lock())
                    export_node_now(*m);
                });
}

} // namespace hesiod

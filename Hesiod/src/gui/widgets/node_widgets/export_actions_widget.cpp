/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <chrono>
#include <format>

#include <QApplication>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QUrl>

#include "meta_qt/ui/theme.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/graph/graph_node_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/export_actions_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/properties_panel_design.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/graph/graph_config.hpp"
#include "hesiod/model/graph/graph_node.hpp"
#include "hesiod/model/utils.hpp"

namespace fs = std::filesystem;

namespace hesiod
{

namespace
{

constexpr int BAKE_ITEM = -1;

HesiodApplication *app()
{
  return static_cast<HesiodApplication *>(QCoreApplication::instance());
}

QString to_qstring(const fs::path &path)
{
  return QDir::toNativeSeparators(QString::fromStdWString(path.wstring()));
}

// point clouds, paths and instances do not depend on the graph resolution
bool writes_raster(const std::string &node_type)
{
  for (const char *word : {"Cloud", "Forest", "Path", "Points", "Rocks"})
    if (node_type.find(word) != std::string::npos)
      return false;
  return true;
}

void reveal(const fs::path &folder)
{
  std::error_code ec;
  fs::create_directories(folder, ec);
  QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdWString(folder.wstring())));
}

} // namespace

fs::path export_node_target(const BaseNode &node)
{
  const auto &container = node.get_meta_group().current();
  if (!container.find("fname"))
    return {};

  const fs::path fname = node.val<fs::path>("fname");
  return resolve_export_directory(fname.parent_path()) / fname.filename();
}

void export_node_now(std::weak_ptr<BaseNode> model)
{
  auto m = model.lock();
  if (!m)
    return;

  const fs::path folder = export_node_target(*m).parent_path();
  const auto     start = fs::file_time_type::clock::now() - std::chrono::seconds(1);

  // bypass 'auto_export' for this one run
  QApplication::setOverrideCursor(Qt::WaitCursor);
  const bool has_auto_export = m->get_meta_group().current().find("auto_export");
  const bool auto_export = has_auto_export && m->val<bool>("auto_export");
  if (has_auto_export)
    m->set_value<bool>("auto_export", true);
  m->compute();
  if (has_auto_export)
    m->set_value<bool>("auto_export", auto_export);
  QApplication::restoreOverrideCursor();

  // what the run wrote, told by the files it touched
  int             count = 0;
  fs::path        written;
  std::error_code ec;
  for (const auto &entry : fs::directory_iterator(folder, ec))
    if (entry.is_regular_file(ec) && entry.last_write_time(ec) >= start)
    {
      ++count;
      written = entry.path();
    }

  const std::string where = to_qstring(folder).toStdString();
  std::string       msg;
  if (count == 0)
    msg = std::format("Nothing was exported to {}: is the node's input connected?",
                      where);
  else if (count == 1)
    msg = std::format("Exported {} to {}",
                      QString::fromStdWString(written.filename().wstring()).toStdString(),
                      where);
  else
    msg = std::format("Exported {} files to {}", count, where);

  Logger::log()->info("export_node_now: {}", msg);
  app()->notify(msg, 8000);
}

ExportActionsWidget::ExportActionsWidget(std::weak_ptr<GraphNode>  p_graph_node,
                                         const std::string        &node_id,
                                         QPointer<GraphNodeWidget> p_gnw,
                                         QWidget                  *parent)
    : QWidget(parent), p_graph_node(p_graph_node), node_id(node_id), p_gnw(p_gnw)
{
  BaseNode *p_node = this->node();
  if (!p_node)
    return;

  const PropertiesPanelDesign &panel = properties_panel_design();
  const QColor accent = panel.theme ? panel.theme->accent
                                    : this->palette().color(QPalette::Highlight);
  const QColor dim = panel.theme ? panel.theme->ink_dim
                                 : this->palette().color(QPalette::PlaceholderText);

  auto *layout = new QVBoxLayout(this);
  const int margin = panel.has_own_chrome && panel.theme
                         ? panel.theme->metrics.section_card_margin
                         : 4;
  layout->setContentsMargins(margin, 6, margin, 6);
  layout->setSpacing(6);

  // --- export now / open folder

  auto *row = new QHBoxLayout;
  row->setSpacing(6);

  auto *export_btn = new QPushButton(HSD_ICON("export"), "Export Now", this);
  export_btn->setObjectName("ExportNowButton");
  export_btn->setCursor(Qt::PointingHandCursor);
  export_btn->setMinimumHeight(30);
  export_btn->setToolTip("Write the file now, whether or not auto export is on");
  export_btn->setStyleSheet(
      QString("QPushButton#ExportNowButton { background: %1; color: white;"
              " font-weight: 600; border: none; border-radius: 6px; padding: 4px 12px; }"
              "QPushButton#ExportNowButton:hover { background: %2; }"
              "QPushButton#ExportNowButton:pressed { background: %3; }")
          .arg(accent.name(), accent.lighter(112).name(), accent.darker(115).name()));
  row->addWidget(export_btn, 1);

  auto *folder_btn = new QToolButton(this);
  folder_btn->setIcon(HSD_ICON("folder_open"));
  folder_btn->setToolTip("Open the export folder");
  folder_btn->setAccessibleName("Open the export folder");
  folder_btn->setCursor(Qt::PointingHandCursor);
  folder_btn->setFixedSize(30, 30);
  row->addWidget(folder_btn);

  layout->addLayout(row);

  // --- where it goes

  this->target_label = new QLabel(this);
  this->target_label->setStyleSheet(QString("color: %1;").arg(dim.name()));
  this->target_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
  this->target_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  layout->addWidget(this->target_label);

  // --- resolution (the graph's)

  if (writes_raster(p_node->get_node_type()))
  {
    auto *res_row = new QHBoxLayout;
    auto *res_label = new QLabel("Resolution", this);
    this->resolution_combo = new QComboBox(this);
    // sized by its field, not its longest entry: that one widened the panel
    this->resolution_combo->setSizeAdjustPolicy(
        QComboBox::AdjustToMinimumContentsLengthWithIcon);
    this->resolution_combo->setMinimumContentsLength(10);
    this->resolution_combo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    this->resolution_combo->setToolTip(
        "The graph's resolution: every node is computed at this size and the export "
        "writes it.\nChanging it recomputes the whole graph.");
    res_row->addWidget(res_label);
    res_row->addWidget(this->resolution_combo, 1);
    layout->addLayout(res_row);

    this->connect(this->resolution_combo,
                  &QComboBox::activated,
                  this,
                  &ExportActionsWidget::on_resolution_activated);
  }

  // --- connections

  this->connect(export_btn,
                &QPushButton::clicked,
                this,
                [this]()
                {
                  if (BaseNode *p = this->node())
                    export_node_now(p->get_shared());
                  this->refresh();
                });

  this->connect(folder_btn,
                &QToolButton::clicked,
                this,
                [this]()
                {
                  if (BaseNode *p = this->node())
                    reveal(export_node_target(*p).parent_path());
                });

  if (this->p_gnw)
    this->connect(this->p_gnw,
                  &GraphNodeWidget::config_changed,
                  this,
                  &ExportActionsWidget::refresh);

  // the file name is an attribute: follow its edits
  this->post_update_conn = p_node->post_update_event.subscribe(
      [this](gnode::Node &)
      { QMetaObject::invokeMethod(this, [this]() { this->refresh(); }, Qt::QueuedConnection); });

  this->refresh();
}

BaseNode *ExportActionsWidget::node() const
{
  auto gno = this->p_graph_node.lock();
  return gno ? gno->get_node_ref_by_id<BaseNode>(this->node_id) : nullptr;
}

void ExportActionsWidget::refresh()
{
  BaseNode *p_node = this->node();
  if (!p_node)
    return;

  this->target_path = to_qstring(export_node_target(*p_node));
  this->target_label->setToolTip(this->target_path);
  this->update_target_text();

  auto gno = this->p_graph_node.lock();
  if (!this->resolution_combo || !gno || !gno->get_config_ref())
    return;

  // the longest side picks the size, the shape keeps the graph's aspect
  const glm::ivec2 shape = gno->get_config_ref()->shape;
  const int        longest = std::max(shape.x, shape.y);

  std::vector<int> sizes = {512, 1024, 2048, 4096};
  if (std::ranges::find(sizes, longest) == sizes.end())
  {
    sizes.push_back(longest);
    std::ranges::sort(sizes);
  }

  QSignalBlocker blocker(this->resolution_combo);
  this->resolution_combo->clear();
  for (int size : sizes)
  {
    const int w = std::max(1, shape.x * size / longest);
    const int h = std::max(1, shape.y * size / longest);
    this->resolution_combo->addItem(QString("%1 × %2").arg(w).arg(h), size);
    if (size == longest)
      this->resolution_combo->setCurrentIndex(this->resolution_combo->count() - 1);
  }
  this->resolution_combo->insertSeparator(this->resolution_combo->count());
  this->resolution_combo->addItem(HSD_ICON("menu_bake_export"),
                                  "Higher, for the export only (Bake)…",
                                  BAKE_ITEM);
}

void ExportActionsWidget::on_resolution_activated(int index)
{
  const int size = this->resolution_combo->itemData(index).toInt();

  if (size == BAKE_ITEM)
  {
    this->refresh(); // back to the graph's resolution in the combo
    QMetaObject::invokeMethod(app(), "on_export_batch", Qt::QueuedConnection);
    return;
  }

  auto gno = this->p_graph_node.lock();
  if (!gno || !gno->get_config_ref() || !this->p_gnw)
    return;

  GraphConfig      config = *gno->get_config_ref();
  const int        longest = std::max(config.shape.x, config.shape.y);
  const glm::ivec2 new_shape = {std::max(1, config.shape.x * size / longest),
                                std::max(1, config.shape.y * size / longest)};
  if (new_shape == config.shape)
    return;

  config.set_shape(new_shape);

  // the graph rebuild can replace this panel: leave the slot before it runs
  QPointer<GraphNodeWidget> gnw = this->p_gnw;
  QTimer::singleShot(0,
                     gnw,
                     [gnw, config]()
                     {
                       if (gnw)
                         gnw->apply_new_config(config);
                     });
}

void ExportActionsWidget::resizeEvent(QResizeEvent *event)
{
  QWidget::resizeEvent(event);
  this->update_target_text();
}

void ExportActionsWidget::update_target_text()
{
  if (!this->target_label)
    return;

  const QString prefix = "Saves to  ";
  const QFontMetrics fm = this->target_label->fontMetrics();
  const int width = std::max(40, this->target_label->width() - fm.horizontalAdvance(prefix));
  this->target_label->setText(prefix +
                              fm.elidedText(this->target_path, Qt::ElideMiddle, width));
}

} // namespace hesiod

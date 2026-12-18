/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <filesystem>
#include <format>
#include <vector>

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScopeGuard>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include "highmap/virtual_array/virtual_array.hpp"
#include "highmap/virtual_array/virtual_texture.hpp"

#include "meta/core/attribute_container.hpp"
#include "meta/presets/choice.hpp"
#include "meta_qt/designs/industrial/editor_style.hpp"
#include "meta_qt/meta_widget.hpp"
#include "meta_qt/ui/design_registry.hpp"
#include "meta_qt/ui/theme.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/node_widgets/export_actions_widget.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/utils.hpp"

namespace fs = std::filesystem;

namespace hesiod
{

namespace
{

constexpr const char *A_AUTO_EXPORT = "auto_export";
constexpr const char *A_FNAME = "fname";
constexpr const char *A_RESOLUTION = "resolution";

constexpr int BAKE_ITEM = -1;

QString to_qstring(const fs::path &path)
{
  return QDir::toNativeSeparators(QString::fromStdWString(path.wstring()));
}

// point clouds, paths and instances do not depend on the graph resolution
bool writes_raster(const BaseNode &node)
{
  for (int k = 0; k < node.get_nports(); ++k)
  {
    const std::string type = node.get_data_type(k);
    if (type == typeid(hmap::VirtualArray).name() ||
        type == typeid(hmap::VirtualTexture).name())
      return true;
  }
  return false;
}

// the folder only: the name comes from the filename pattern, which can hold a
// time stamp or an increment known at export time
fs::path export_folder(const BaseNode &node)
{
  if (!node.get_meta_group().current().find(A_FNAME))
    return {};

  return resolve_export_directory(node.val<fs::path>(A_FNAME).parent_path())
      .lexically_normal();
}

// the shape with its longest side at `size`
glm::ivec2 scaled_shape(const glm::ivec2 &shape, int size)
{
  const int longest = std::max(shape.x, shape.y);
  return {std::max(1, shape.x * size / longest), std::max(1, shape.y * size / longest)};
}

std::string result_message(const ExportResult &result)
{
  if (result.busy)
    return "The graph is still computing, export again once it is done";
  if (result.failed)
    return "The export failed, see the log";
  if (result.files.empty())
    return "Nothing was exported: is the node's input connected?";

  const std::string where = to_qstring(
                                result.files.front().parent_path().lexically_normal())
                                .toStdString();

  if (result.files.size() == 1)
    return std::format("Exported {} to {}",
                       to_qstring(result.files.front().filename()).toStdString(),
                       where);

  return std::format("Exported {} files to {}", result.files.size(), where);
}

} // namespace

void export_node_now(BaseNode &node)
{
  ExportResult result;
  {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto guard = qScopeGuard([]() { QApplication::restoreOverrideCursor(); });
    result = node.export_now();
  }

  const std::string msg = result_message(result);

  Logger::log()->info("export_node_now: {}", msg);
  HSD_APP->notify(msg, 8000);
}

// =====================================
// ExportActionsWidget
// =====================================

struct ExportActionsWidget::Impl
{
  ExportActionsWidget   *q = nullptr;
  NodeResolver           resolver;
  std::string            design;
  meta::qt::RowContext   ctx;
  const meta::qt::Theme *theme = nullptr;
  bool                   as_card = false;

  QVBoxLayout *layout = nullptr;
  QLabel      *folder_label = nullptr;
  QString      folder;

  /// The graph's resolution as a row like the others. The attribute is a local
  /// copy for the row to edit, rebuilt whenever the graph's shape changes.
  std::unique_ptr<meta::AttributeContainer> options;
  meta::qt::MetaWidget                     *resolution_row = nullptr;
  glm::ivec2                                shape = {0, 0};

  BaseNode *node() const { return this->resolver ? this->resolver() : nullptr; }

  void on_resolution_edited();
  void rebuild_resolution_row();
  void sync();
  void update_folder_text();
};

void ExportActionsWidget::Impl::on_resolution_edited()
{
  if (!this->options)
    return;

  int &size = this->options->value<int>(A_RESOLUTION);

  const int picked = size;
  const int current = std::max(this->shape.x, this->shape.y);
  if (picked == current)
    return;

  if (picked == BAKE_ITEM)
  {
    // an entry that opens a dialog, not a size: the graph keeps its own
    size = current;
    this->resolution_row->sync_widget_from_model();
    Q_EMIT this->q->bake_requested();
    return;
  }

  Q_EMIT this->q->resolution_picked(scaled_shape(this->shape, picked));
}

void ExportActionsWidget::Impl::rebuild_resolution_row()
{
  // the row refers to the attribute, it goes first
  delete this->resolution_row;
  this->resolution_row = nullptr;
  this->options.reset();

  // the longest side picks the size, the shape keeps the graph's aspect
  const int longest = std::max(this->shape.x, this->shape.y);
  if (this->shape.x <= 0 || this->shape.y <= 0)
    return;

  std::vector<int> sizes = {512, 1024, 2048, 4096};
  if (std::ranges::find(sizes, longest) == sizes.end())
  {
    sizes.push_back(longest);
    std::ranges::sort(sizes);
  }

  std::vector<std::pair<int, std::string>> items;
  for (const int size : sizes)
  {
    const glm::ivec2 s = scaled_shape(this->shape, size);
    items.push_back({size, std::format("{} × {}", s.x, s.y)});
  }
  items.push_back({BAKE_ITEM, "Higher, export only (Bake)…"});

  this->options = std::make_unique<meta::AttributeContainer>();
  auto &attr = meta::presets::enum_choice(*this->options,
                                          A_RESOLUTION,
                                          "Resolution",
                                          items,
                                          longest);

  this->resolution_row = meta::qt::render_row(&attr, this->design, this->ctx, this->q);
  if (!this->resolution_row)
    return;

  this->resolution_row->setToolTip(
      "The graph's resolution: every node is computed at this size and the export "
      "writes it.\nChanging it recomputes the whole graph.");
  this->layout->addWidget(this->resolution_row);

  // queued: the graph rebuild that follows replaces the row that is emitting
  QObject::connect(
      this->resolution_row,
      &meta::qt::MetaWidget::edit_ended,
      this->q,
      [this]() { this->on_resolution_edited(); },
      Qt::QueuedConnection);
}

void ExportActionsWidget::Impl::sync()
{
  BaseNode *p_node = this->node();
  if (!p_node)
    return;

  this->folder = to_qstring(export_folder(*p_node));
  this->folder_label->setToolTip(this->folder);
  this->update_folder_text();

  if (!writes_raster(*p_node))
    return;

  if (const glm::ivec2 new_shape = p_node->cfg().shape; new_shape != this->shape)
  {
    this->shape = new_shape;
    this->rebuild_resolution_row();
  }
}

void ExportActionsWidget::Impl::update_folder_text()
{
  const QString      prefix = "Saves to  ";
  const QFontMetrics fm = this->folder_label->fontMetrics();
  const int          width = std::max(40,
                             this->folder_label->width() - fm.horizontalAdvance(prefix));
  this->folder_label->setText(prefix +
                              fm.elidedText(this->folder, Qt::ElideMiddle, width));
}

ExportActionsWidget::ExportActionsWidget(NodeResolver                resolver,
                                         const std::string          &design,
                                         const meta::qt::RowContext &row_context,
                                         bool                        as_card,
                                         QWidget                    *parent)
    : QWidget(parent), impl(std::make_unique<Impl>())
{
  Logger::log()->trace("ExportActionsWidget::ExportActionsWidget");

  this->impl->q = this;
  this->impl->resolver = std::move(resolver);
  this->impl->design = design;
  this->impl->ctx.theme = row_context.theme; // the defaults are the node's, not ours
  this->impl->theme = row_context.theme ? row_context.theme
                                        : &meta::qt::ThemeRegistry::instance().fallback();
  this->impl->as_card = as_card;

  this->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

  // --- export now / open folder / where it goes

  auto *actions = new QWidget(this);
  auto *actions_layout = new QVBoxLayout(actions);
  actions_layout->setContentsMargins(0, 0, 0, 0);

  auto *row = new QHBoxLayout;
  row->setSpacing(6);

  auto *export_btn = new QPushButton(HSD_ICON("export"), "Export Now", actions);
  export_btn->setToolTip("Write the files now, whether or not auto export is on");
  row->addWidget(export_btn, 1);

  auto *folder_btn = new QToolButton(actions);
  folder_btn->setIcon(HSD_ICON("folder_open"));
  folder_btn->setToolTip("Open the export folder");
  folder_btn->setAccessibleName("Open the export folder");
  row->addWidget(folder_btn);

  this->impl->folder_label = new QLabel(actions);
  this->impl->folder_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

  actions_layout->addLayout(row);
  actions_layout->addWidget(this->impl->folder_label);

  // --- layout

  auto *layout = new QVBoxLayout(this);
  layout->setSpacing(4);
  this->impl->layout = layout;

  if (as_card)
  {
    // buttons and labels as in the editor rows of the sections, and the insets
    // of a section card, see PostProcessDock
    meta::qt::industrial::style_editor(actions, *this->impl->theme);

    const meta::qt::Metrics &m = this->impl->theme->metrics;
    layout->setContentsMargins(m.section_card_margin + m.section_body_padding_x_narrow,
                               m.section_card_gap / 2 + m.section_body_padding_y,
                               m.section_card_margin + m.section_body_padding_x_narrow,
                               m.section_card_gap / 2 + m.section_body_padding_y);
  }
  else
  {
    layout->setContentsMargins(0, 4, 0, 4);
  }

  layout->addWidget(actions);

  // --- connections

  this->connect(export_btn,
                &QPushButton::clicked,
                this,
                [this]()
                {
                  if (BaseNode *p_node = this->impl->node())
                    export_node_now(*p_node);
                });

  this->connect(folder_btn,
                &QToolButton::clicked,
                this,
                [this]()
                {
                  BaseNode *p_node = this->impl->node();
                  if (!p_node)
                    return;

                  const fs::path  folder = export_folder(*p_node);
                  std::error_code ec;
                  fs::create_directories(folder, ec);
                  QDesktopServices::openUrl(
                      QUrl::fromLocalFile(QString::fromStdWString(folder.wstring())));
                });

  this->sync_from_model();
}

ExportActionsWidget::~ExportActionsWidget()
{
  // before the attribute it refers to
  delete this->impl->resolution_row;
}

bool ExportActionsWidget::is_needed(const BaseNode &node)
{
  return node.get_meta_group().current().find(A_AUTO_EXPORT) != nullptr;
}

void ExportActionsWidget::sync_from_model() { this->impl->sync(); }

void ExportActionsWidget::paintEvent(QPaintEvent *)
{
  if (!this->impl->as_card)
    return;

  const meta::qt::Theme   &theme = *this->impl->theme;
  const meta::qt::Metrics &m = theme.metrics;

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(Qt::NoPen);
  painter.setBrush(theme.section_surface);
  painter.drawRoundedRect(this->rect().adjusted(m.section_card_margin,
                                                m.section_card_gap / 2,
                                                -m.section_card_margin,
                                                -m.section_card_gap / 2),
                          m.section_card_radius,
                          m.section_card_radius);
}

void ExportActionsWidget::resizeEvent(QResizeEvent *event)
{
  QWidget::resizeEvent(event);
  this->impl->update_folder_text();
}

} // namespace hesiod

/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <unordered_map>
#include <unordered_set>

#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>

#include "highmap/colorize.hpp"
#include "highmap/virtual_array/virtual_array.hpp"
#include "highmap/virtual_array/virtual_texture.hpp"

#include "gnode/graph_worker.hpp"
#include "gnodegui/graphics_node.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/containers/graph_manager_widget.hpp"
#include "hesiod/gui/widgets/containers/panel_frame.hpp"
#include "hesiod/gui/widgets/controls/grip_splitter.hpp"
#include "hesiod/gui/widgets/dialogs/string_input_dialog.hpp"
#include "hesiod/gui/widgets/graph/coord_frame_widget.hpp"
#include "hesiod/gui/widgets/graph_config_widgets/graph_config_dialog.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/graph/graph_node.hpp"
#include "hesiod/model/graph_manager/graph_manager.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/utils.hpp"

namespace hesiod
{

namespace
{

constexpr glm::ivec2 kPreviewImageShape(256, 256);

bool parse_preview_tag(const std::string &tag,
                       std::string       &node_label,
                       std::string       &node_id,
                       std::string       &port_id)
{
  std::vector<std::string> parts = split_string(tag, '/');
  if (parts.size() != 3)
    return false;
  node_label = parts[0];
  node_id = parts[1];
  port_id = parts[2];
  return true;
}

// GraphViewer subclass that routes connection and deletion edits through
// GraphManagerWidget BEFORE mutating either the model or the graphics scene.
class GlobalGraphViewer : public gngui::GraphViewer
{
public:
  using ConnectionHandler = std::function<void(const gngui::LinkEndpoints &)>;
  using DeletionHandler = std::function<void(const std::vector<std::string> &,
                                             const std::vector<gngui::LinkEndpoints> &)>;

  GlobalGraphViewer(std::string       id,
                    ConnectionHandler on_connect,
                    DeletionHandler   on_delete,
                    QWidget          *parent = nullptr)
      : gngui::GraphViewer(std::move(id), parent), on_connect(std::move(on_connect)),
        on_delete(std::move(on_delete))
  {
  }

protected:
  void request_connection(const gngui::LinkEndpoints &link) override
  {
    if (this->on_connect)
      this->on_connect(link);
  }

  void request_deletion(const std::vector<std::string>          &node_ids,
                        const std::vector<gngui::LinkEndpoints> &links) override
  {
    if (this->on_delete)
      this->on_delete(node_ids, links);
  }

private:
  ConnectionHandler on_connect;
  DeletionHandler   on_delete;
};

} // namespace

// =====================================
// GraphNodeProxy
// =====================================
GraphNodeProxy::GraphNodeProxy(std::weak_ptr<GraphNode> model, QObject *owner)
    : model(std::move(model))
{
  this->setParent(owner);
  if (auto g = this->model.lock())
  {
    g->ports_updated = [safe_this = QPointer(this)]()
    {
      if (safe_this)
        Q_EMIT safe_this->ports_changed();
    };
  }
}

std::string GraphNodeProxy::get_id() const
{
  if (auto g = this->model.lock())
    return g->get_id();
  return {};
}

void GraphNodeProxy::set_id(const std::string &id)
{
  if (auto g = this->model.lock())
    g->set_id(id);
}

std::string GraphNodeProxy::get_caption() const
{
  if (auto g = this->model.lock())
    return g->get_id();
  return {};
}

std::string GraphNodeProxy::get_category() const { return "Terrain"; }

std::string GraphNodeProxy::get_comment() const { return {}; }

std::string GraphNodeProxy::get_tool_tip_text() const
{
  if (auto g = this->model.lock())
    return "Terrain Graph: " + g->get_id();
  return {};
}

int GraphNodeProxy::get_nports() const
{
  if (auto g = this->model.lock())
    return g->get_nports();
  return 0;
}

std::string GraphNodeProxy::get_port_caption(int index) const
{
  if (auto g = this->model.lock())
    return g->get_port_label(index);
  return {};
}

gngui::PortType GraphNodeProxy::get_port_type(int index) const
{
  if (auto g = this->model.lock())
    return g->get_port_type(g->get_port_label(index)) == gnode::PortType::OUT
               ? gngui::PortType::Output
               : gngui::PortType::Input;
  return gngui::PortType::Input;
}

std::string GraphNodeProxy::get_data_type(int index) const
{
  if (auto g = this->model.lock())
    return g->gnode::Node::get_data_type(index);
  return {};
}

void *GraphNodeProxy::get_data_ref(int index) const
{
  if (auto g = this->model.lock())
    return g->get_value_ref_void(index);
  return nullptr;
}

std::unordered_map<std::string, std::string> GraphNodeProxy::consume_port_renames()
{
  if (auto g = this->model.lock())
    return g->consume_port_renames();
  return {};
}

// =====================================
// GraphPreviewLayerWidget
// =====================================
GraphPreviewLayerWidget::GraphPreviewLayerWidget(std::weak_ptr<GraphNode> p_graph_node,
                                                 QWidget                 *parent)
    : QWidget(parent), p_graph_node(p_graph_node)
{
  auto *layout = new QHBoxLayout(this);
  layout->setContentsMargins(4, 2, 4, 2);
  layout->setSpacing(4);

  auto *label = new QLabel(tr("Layer:"), this);
  layout->addWidget(label);

  this->combobox = new QComboBox(this);
  this->combobox->setMinimumWidth(140);
  layout->addWidget(this->combobox, 1);

  this->update_combobox();

  this->connect(this->combobox,
                QOverload<int>::of(&QComboBox::currentIndexChanged),
                this,
                &GraphPreviewLayerWidget::on_combobox_changed);
}

std::string GraphPreviewLayerWidget::get_current_bg_tag() const
{
  return this->current_bg_tag;
}

GraphNode *GraphPreviewLayerWidget::get_p_graph_node()
{
  auto gno = this->p_graph_node.lock();
  return gno ? gno.get() : nullptr;
}

void GraphPreviewLayerWidget::json_from(nlohmann::json const &json)
{
  if (!json.is_object())
    return;

  std::string tag = "NONE";
  json_safe_get(json, "current_bg_tag", tag);

  const QSignalBlocker blocker(this->combobox);
  const int            idx = this->combobox->findText(QString::fromStdString(tag));
  this->combobox->setCurrentIndex(idx >= 0 ? idx : 0);
  this->current_bg_tag = this->combobox->currentText().toStdString();
}

nlohmann::json GraphPreviewLayerWidget::json_to() const
{
  nlohmann::json json;
  json["current_bg_tag"] = this->current_bg_tag;
  return json;
}

void GraphPreviewLayerWidget::on_combobox_changed()
{
  Logger::log()->trace("GraphPreviewLayerWidget::on_combobox_changed");

  const std::string new_tag = this->combobox->currentText().toStdString();
  if (new_tag == this->current_bg_tag)
    return;

  this->current_bg_tag = new_tag;
  Q_EMIT this->preview_selection_changed();
  Q_EMIT this->has_changed();
}

bool GraphPreviewLayerWidget::sample_elevation_array(hmap::Array &out_array,
                                                     float       &vmin,
                                                     float       &vmax) const
{
  auto gno = this->p_graph_node.lock();
  if (!gno)
    return false;

  std::string node_label, node_id, port_id;
  if (!parse_preview_tag(this->current_bg_tag, node_label, node_id, port_id))
    return false;

  BaseNode *p_node = gno->get_node_ref_by_id<BaseNode>(node_id);
  if (!p_node || !p_node->has_port<hmap::VirtualArray>(port_id))
    return false;

  auto *p_h = p_node->get_value_ref<hmap::VirtualArray>(port_id);
  if (!p_h)
    return false;

  out_array = p_h->to_array(kPreviewImageShape, p_node->cfg().cm_cpu);
  vmin = out_array.min();
  vmax = out_array.max();

  Logger::log()->trace("GraphPreviewLayerWidget::sample_elevation_array: graph={}, "
                       "vmin={}, vmax={}",
                       gno->get_id(),
                       vmin,
                       vmax);
  return true;
}

bool GraphPreviewLayerWidget::get_elevation_range(float &vmin, float &vmax) const
{
  hmap::Array tmp;
  return this->sample_elevation_array(tmp, vmin, vmax);
}

void GraphPreviewLayerWidget::update_bg_image(float              vmin,
                                              float              vmax,
                                              const hmap::Array *cached_array)
{
  auto gno = this->p_graph_node.lock();
  if (!gno)
    return;

  Logger::log()->trace("GraphPreviewLayerWidget::update_bg_image: graph={}, "
                       "vmin={}, vmax={}",
                       gno->get_id(),
                       vmin,
                       vmax);

  std::string node_label, node_id, port_id;
  if (!parse_preview_tag(this->current_bg_tag, node_label, node_id, port_id))
  {
    Q_EMIT this->bg_image_updated(gno->get_id(), QImage());
    return;
  }

  BaseNode *p_node = gno->get_node_ref_by_id<BaseNode>(node_id);
  if (!p_node)
  {
    Q_EMIT this->bg_image_updated(gno->get_id(), QImage());
    return;
  }

  QImage               image;
  std::vector<uint8_t> img;
  QImage::Format       img_format = QImage::Format_RGB888;
  const glm::ivec2     shape_img = kPreviewImageShape;

  if (p_node->has_port<hmap::VirtualArray>(port_id))
  {
    const float safe_vmax = (vmax > vmin) ? vmax : (vmin + 1.f);

    if (cached_array)
    {
      img = hmap::colorize(*cached_array,
                           vmin,
                           safe_vmax,
                           hmap::Cmap::NIPY_SPECTRAL,
                           true)
                .to_img_8bit();
    }
    else if (auto *p_h = p_node->get_value_ref<hmap::VirtualArray>(port_id))
    {
      hmap::Array array = p_h->to_array(shape_img, p_node->cfg().cm_cpu);
      img = hmap::colorize(array, vmin, safe_vmax, hmap::Cmap::NIPY_SPECTRAL, true)
                .to_img_8bit();
    }
  }
  else if (p_node->has_port<hmap::Array>(port_id))
  {
    if (auto *p_a = p_node->get_value_ref<hmap::Array>(port_id))
    {
      hmap::Array array = p_a->resample_to_shape_nearest(shape_img);
      const float amin = array.min();
      const float amax = array.max();
      img = hmap::colorize(array,
                           amin,
                           (amax > amin) ? amax : (amin + 1.f),
                           hmap::Cmap::NIPY_SPECTRAL,
                           true)
                .to_img_8bit();
    }
  }
  else if (p_node->has_port<hmap::VirtualTexture>(port_id))
  {
    if (auto *p_tex = p_node->get_value_ref<hmap::VirtualTexture>(port_id))
    {
      if (p_tex->channels() >= 3)
      {
        img = p_tex->to_img_8bit(shape_img, p_node->cfg().cm_cpu);
        img_format = QImage::Format_RGBA8888;
      }
    }
  }
  else if (p_node->has_port<hmap::Cloud>(port_id))
  {
    if (auto *p_cloud = p_node->get_value_ref<hmap::Cloud>(port_id))
    {
      if (p_cloud->size() > 0)
      {
        hmap::Array array(shape_img);
        p_cloud->to_array(array);
        img = hmap::colorize(array, 0.f, 1.f, hmap::Cmap::MAGMA, false).to_img_8bit();
      }
    }
  }
  else if (p_node->has_port<hmap::Path>(port_id))
  {
    if (auto *p_path = p_node->get_value_ref<hmap::Path>(port_id))
    {
      if (p_path->size() > 0)
      {
        hmap::Array array(shape_img);
        hmap::Path  path = *p_path;
        path.remap_values(0.1f, 1.f);
        path.to_array(array);
        img = hmap::colorize(array, 0.f, 1.f, hmap::Cmap::MAGMA, false).to_img_8bit();
      }
    }
  }

  if (!img.empty())
    image = QImage(img.data(), shape_img.x, shape_img.y, img_format).copy();

  Q_EMIT this->bg_image_updated(gno->get_id(), image);
}

void GraphPreviewLayerWidget::update_combobox()
{
  auto gno = this->p_graph_node.lock();
  if (!gno)
    return;

  const std::string tag_bckp = this->current_bg_tag;

  const QSignalBlocker blocker(this->combobox);
  this->combobox->clear();
  this->combobox->addItem("NONE");

  bool is_current_tag_in_combo = false;

  for (const auto &[id, node] : gno->get_nodes())
  {
    for (const auto &port : node->get_ports())
    {
      const std::string dtype = port->get_data_type();
      if (dtype == typeid(hmap::VirtualArray).name() ||
          dtype == typeid(hmap::VirtualTexture).name())
      {
        const std::string tag = node->get_label() + "/" + node->get_id() + "/" +
                                port->get_label();
        this->combobox->addItem(QString::fromStdString(tag));

        if (tag_bckp == tag)
          is_current_tag_in_combo = true;
      }
    }
  }

  if (is_current_tag_in_combo)
  {
    this->combobox->setCurrentText(QString::fromStdString(tag_bckp));
    return;
  }

  this->combobox->setCurrentIndex(0);

  if (this->current_bg_tag != "NONE")
  {
    this->current_bg_tag = "NONE";
    Q_EMIT this->preview_selection_changed();
  }
}

// =====================================
// GraphManagerWidget
// =====================================
GraphManagerWidget::GraphManagerWidget(std::weak_ptr<GraphManager> p_graph_manager,
                                       QWidget                    *parent)
    : QWidget(parent), p_graph_manager(p_graph_manager)
{
  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  this->setWindowTitle(tr("Hesiod - Graph Layout Manager"));
  this->setObjectName("hsdBase");
  this->setAttribute(Qt::WA_StyledBackground);

  auto *main_layout = new QVBoxLayout(this);
  main_layout->setContentsMargins(6, 6, 6, 6);
  main_layout->setSpacing(6);

  // --- Split pane: Left = Global Graph Editor, Right = World Editor (CoordFrameWidget)

  auto *splitter = new GripSplitter(Qt::Horizontal, this);

  this->graph_viewer = new GlobalGraphViewer(
      "global_graph",
      [this](const gngui::LinkEndpoints &link) { this->handle_connection_request(link); },
      [this](const std::vector<std::string>          &node_ids,
             const std::vector<gngui::LinkEndpoints> &links)
      { this->handle_deletion_request(node_ids, links); },
      this);
  splitter->addWidget(new PanelFrame(this->graph_viewer));

  this->coord_frame_widget = new CoordFrameWidget(gm, this);
  splitter->addWidget(new PanelFrame(this->coord_frame_widget));

  splitter->setStretchFactor(0, 1);
  splitter->setStretchFactor(1, 1);
  main_layout->addWidget(splitter, 1);

  // --- Bottom action bar

  auto *btn_layout = new QHBoxLayout();
  auto *new_button = new QPushButton(tr("New Graph"), this);
  auto *layout_button = new QPushButton(tr("Auto Layout"), this);
  auto *zoom_button = new QPushButton(tr("Zoom"), this);
  auto *snap_button = new QPushButton(tr("Snap Grid"), this);
  snap_button->setCheckable(true);
  snap_button->setChecked(true);

  this->apply_button = new QPushButton(tr("Apply"), this);
  {
    const QColor warn = HSD_CTX.app_settings.colors.warning;
    const QColor fg = (warn.lightnessF() > 0.55) ? QColor(20, 20, 20)
                                                 : QColor(250, 250, 250);
    this->apply_button->setStyleSheet(
        QString("QPushButton:enabled { background-color: %1; border-color: %1; color: "
                "%2; font-weight: 600; }")
            .arg(warn.name(), fg.name()));
  }

  btn_layout->addWidget(new_button);
  btn_layout->addWidget(layout_button);
  btn_layout->addWidget(zoom_button);
  btn_layout->addWidget(snap_button);
  btn_layout->addStretch(1);
  btn_layout->addWidget(this->apply_button);
  main_layout->addLayout(btn_layout);

  // --- Coalescing timer for preview thumbnail refreshes

  this->bg_update_timer = new QTimer(this);
  this->bg_update_timer->setSingleShot(true);
  this->bg_update_timer->setInterval(0);
  this->connect(this->bg_update_timer,
                &QTimer::timeout,
                this,
                &GraphManagerWidget::update_all_bg_images);

  this->setup_reset_actions();

  // CoordFrameWidget already populated its frames in its constructor; populate
  // GraphViewer once without redundant clear/rebuild of CoordFrameWidget.
  this->populate_graph_viewer();

  // --- Connections: GraphViewer (Left Pane)

  this->connect(this->graph_viewer,
                &gngui::GraphViewer::node_double_clicked,
                this,
                [this](const std::string &graph_id)
                { Q_EMIT this->selected_graph_changed(graph_id); });

  this->connect(this->graph_viewer,
                &gngui::GraphViewer::node_selected,
                this,
                [this](const std::string &graph_id)
                {
                  if (this->is_syncing_selection)
                    return;

                  this->is_syncing_selection = true;
                  this->coord_frame_widget->select_frame(graph_id);
                  this->is_syncing_selection = false;
                });

  this->connect(this->graph_viewer,
                &gngui::GraphViewer::node_hovered,
                this,
                [this](const std::string &graph_id)
                { this->coord_frame_widget->set_hovered_frame(graph_id, true); });

  this->connect(this->graph_viewer,
                &gngui::GraphViewer::node_unhovered,
                this,
                [this](const std::string &graph_id)
                { this->coord_frame_widget->set_hovered_frame(graph_id, false); });

  // --- Connections: Buttons & CoordFrameWidget (Right Pane)

  this->connect(this->coord_frame_widget,
                &CoordFrameWidget::frame_selected,
                this,
                [this](const std::string &graph_id)
                {
                  if (this->is_syncing_selection)
                    return;

                  this->is_syncing_selection = true;
                  this->graph_viewer->deselect_all();
                  this->graph_viewer->set_node_as_selected(graph_id);
                  this->is_syncing_selection = false;
                });

  this->connect(this->apply_button,
                &QPushButton::pressed,
                this,
                &GraphManagerWidget::on_apply_changes);

  this->connect(new_button,
                &QPushButton::pressed,
                this,
                &GraphManagerWidget::on_new_graph_request);

  this->connect(layout_button,
                &QPushButton::pressed,
                this,
                [this]()
                {
                  auto gm = this->p_graph_manager.lock();
                  if (!gm)
                    return;

                  // compute_graph_layout_sugiyama indexes vertices in gm->get_nodes()
                  // map order, NOT topological order
                  const auto pts = gm->compute_graph_layout_sugiyama();
                  size_t     i = 0;
                  bool       moved = false;

                  for (const auto &[gid, _] : gm->get_nodes())
                  {
                    if (i >= pts.size())
                      break;

                    if (auto *gn = this->graph_viewer->get_graphics_node_by_id(gid))
                    {
                      const QPointF new_pos(pts[i].x * 300.0, pts[i].y * 200.0);
                      if (gn->pos() != new_pos)
                      {
                        gn->setPos(new_pos);
                        moved = true;
                      }
                    }
                    ++i;
                  }

                  this->graph_viewer->zoom_to_content();

                  if (moved)
                    Q_EMIT this->has_changed();
                });

  this->connect(this->coord_frame_widget,
                &CoordFrameWidget::has_changed,
                this,
                [this]() { this->set_is_dirty(true); });

  this->connect(zoom_button,
                &QPushButton::pressed,
                this->coord_frame_widget,
                &CoordFrameWidget::on_zoom_to_content);

  this->connect(snap_button,
                &QPushButton::toggled,
                this->coord_frame_widget,
                &CoordFrameWidget::set_snap_enabled);

  // single coalesced listener for graph completion (not one per graph item)
  this->connect(this,
                &GraphManagerWidget::update_finished,
                this,
                &GraphManagerWidget::schedule_bg_images_update);

  this->set_is_dirty(false);
  this->restore_window_state();
}

GraphManagerWidget::~GraphManagerWidget()
{
  if (this->bg_update_timer)
    this->bg_update_timer->stop();

  this->clear();
}

void GraphManagerWidget::add_graph_item(const std::string &id, QPointF scene_pos)
{
  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  auto *gno = gm->get_graph_ref_by_id(id);
  if (!gno)
    return;

  auto *proxy = new GraphNodeProxy(gno->get_shared(), this);
  this->node_proxies[id] = proxy;
  this->graph_viewer->add_node(proxy, scene_pos, id);

  auto *preview_widget = new GraphPreviewLayerWidget(gno->get_shared(), nullptr);
  this->preview_widgets[id] = preview_widget;

  if (auto *gn = this->graph_viewer->get_graphics_node_by_id(id))
    gn->set_widget(preview_widget);

  this->connect(preview_widget,
                &GraphPreviewLayerWidget::bg_image_updated,
                this,
                [this](const std::string &gid, QImage image)
                {
                  if (auto *frame = this->coord_frame_widget->get_frame_ref(gid))
                    frame->set_background_image(image);
                });

  this->connect(preview_widget,
                &GraphPreviewLayerWidget::has_changed,
                this,
                [this]() { Q_EMIT this->has_changed(); });

  this->connect(preview_widget,
                &GraphPreviewLayerWidget::preview_selection_changed,
                this,
                &GraphManagerWidget::schedule_bg_images_update);
}

void GraphManagerWidget::clear()
{
  Logger::log()->trace("GraphManagerWidget::clear");

  if (this->bg_update_timer)
    this->bg_update_timer->stop();
  this->bg_images_dirty = false;

  this->preview_widgets.clear();

  if (this->graph_viewer)
    this->graph_viewer->clear();

  // destroy proxies AFTER graph_viewer->clear() so GraphicsNodes disconnect cleanly
  for (auto &[_, proxy] : this->node_proxies)
    delete proxy.data();
  this->node_proxies.clear();

  if (this->coord_frame_widget)
    this->coord_frame_widget->clear();
}

void GraphManagerWidget::closeEvent(QCloseEvent *event)
{
  HSD_CTX.app_settings.window.show_graph_manager_widget = false;
  this->save_window_state();
  QWidget::closeEvent(event);
  Q_EMIT this->window_closed();
}

void GraphManagerWidget::handle_connection_request(const gngui::LinkEndpoints &link)
{
  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  if (link.node_out == link.node_in || gm->is_reachable(link.node_in, link.node_out))
  {
    Logger::log()->warn("GraphManagerWidget: rejected cyclic link {} -> {}",
                        link.node_out,
                        link.node_in);
    return;
  }

  gnode::Node *p_from = gm->get_node(link.node_out);
  gnode::Node *p_to = gm->get_node(link.node_in);
  if (!p_from || !p_to)
    return;

  const int port_out_idx = p_from->get_port_index(link.port_out);
  const int port_in_idx = p_to->get_port_index(link.port_in);
  if (port_out_idx < 0 || port_in_idx < 0)
    return;

  if (p_from->get_port_type(link.port_out) != gnode::PortType::OUT ||
      p_to->get_port_type(link.port_in) != gnode::PortType::IN)
    return;

  if (p_from->get_data_type(port_out_idx) != p_to->get_data_type(port_in_idx))
  {
    Logger::log()->warn("GraphManagerWidget: rejected incompatible link {}/{} -> {}/{}",
                        link.node_out,
                        link.port_out,
                        link.node_in,
                        link.port_in);
    return;
  }

  // check if an existing link already occupies this input port
  std::optional<gngui::LinkEndpoints> existing_to_replace;
  for (const auto &existing : gm->get_links())
  {
    if (existing.to == link.node_in && existing.port_to == port_in_idx)
    {
      if (existing.from == link.node_out && existing.port_from == port_out_idx)
        return; // identical link already exists

      if (gnode::Node *p_existing_from = gm->get_node(existing.from))
      {
        existing_to_replace = gngui::LinkEndpoints{
            existing.from,
            p_existing_from->get_port_label(existing.port_from),
            link.node_in,
            link.port_in};
      }
      break;
    }
  }

  gm->get_worker().cancel();

  if (existing_to_replace)
  {
    gm->remove_link(existing_to_replace->node_out,
                    existing_to_replace->port_out,
                    existing_to_replace->node_in,
                    existing_to_replace->port_in);
    this->graph_viewer->erase_link(*existing_to_replace);
  }

  if (gm->new_link(link.node_out, link.port_out, link.node_in, link.port_in))
  {
    this->graph_viewer->add_link(link.node_out,
                                 link.port_out,
                                 link.node_in,
                                 link.port_in);
    this->coord_frame_widget->update_frames_z_depth();
    gm->update(link.node_in);
    Q_EMIT this->has_changed();
  }
}

void GraphManagerWidget::handle_deletion_request(
    const std::vector<std::string>          &node_ids,
    const std::vector<gngui::LinkEndpoints> &links)
{
  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  // deduplicate valid node IDs and preserve at least one graph in the project
  std::vector<std::string>        valid_nodes;
  std::unordered_set<std::string> deleting_nodes;

  for (const auto &gid : node_ids)
  {
    if (!gm->is_graph_id_available(gid) && deleting_nodes.insert(gid).second)
      valid_nodes.push_back(gid);
  }

  if (!valid_nodes.empty() && valid_nodes.size() >= gm->get_nodes().size())
  {
    Logger::log()->warn("GraphManagerWidget: cannot delete the last remaining graph");
    valid_nodes.clear();
    deleting_nodes.clear();
  }

  if (valid_nodes.empty() && links.empty())
    return;

  // collect downstream graphs whose inputs will change (excluding deleted ones)
  std::unordered_set<std::string> affected_set;

  for (const auto &link : links)
    if (!deleting_nodes.contains(link.node_in))
      affected_set.insert(link.node_in);

  for (const auto &gid : valid_nodes)
  {
    for (const auto &dw : gm->get_connectivity_downstream(gid))
      if (!deleting_nodes.contains(dw))
        affected_set.insert(dw);
  }

  gm->get_worker().cancel();

  bool changed = false;

  for (const auto &link : links)
  {
    if (gm->remove_link(link.node_out, link.port_out, link.node_in, link.port_in))
    {
      this->graph_viewer->erase_link(link);
      changed = true;
    }
  }

  for (const auto &gid : valid_nodes)
  {
    this->remove_graph_internal(gid);
    changed = true;
  }

  if (!changed)
    return;

  this->coord_frame_widget->update_frames_z_depth();

  if (!valid_nodes.empty())
    Q_EMIT this->graph_removed();

  if (!affected_set.empty())
  {
    std::vector<std::string> affected(affected_set.begin(), affected_set.end());
    gm->update(affected);
  }

  this->schedule_bg_images_update();
  Q_EMIT this->has_changed();
}

void GraphManagerWidget::hideEvent(QHideEvent *event)
{
  this->save_window_state();
  QWidget::hideEvent(event);
}

void GraphManagerWidget::json_from(nlohmann::json const &json)
{
  if (json.contains("graph_viewer"))
  {
    // restore node positions without clearing model-created nodes
    const auto &gv_json = json["graph_viewer"];
    if (gv_json.contains("nodes") && gv_json["nodes"].is_array())
    {
      for (const auto &jn : gv_json["nodes"])
      {
        const std::string id = jn.value("id", "");
        if (auto *gn = this->graph_viewer->get_graphics_node_by_id(id))
        {
          if (jn.contains("scene_position.x") && jn.contains("scene_position.y"))
          {
            gn->setPos(jn["scene_position.x"].get<double>(),
                       jn["scene_position.y"].get<double>());
          }
        }
      }
    }
  }

  if (json.contains("frames") && json["frames"].is_object())
  {
    for (auto &[id, pw] : this->preview_widgets)
      if (pw && json["frames"].contains(id))
        pw->json_from(json["frames"][id]);
  }

  if (json.contains("window") && json["window"].is_object())
  {
    const auto &jw = json["window"];
    int         x = jw.value("x", this->x());
    int         y = jw.value("y", this->y());
    int         w = jw.value("w", this->width());
    int         h = jw.value("h", this->height());
    if (w > 0 && h > 0)
    {
      HSD_CTX.app_settings.window.geom_graph_manager = {x, y, w, h};
      this->restore_window_state();
    }

    if (jw.contains("visible") && jw["visible"].is_boolean())
    {
      const bool vis = jw["visible"].get<bool>();
      HSD_CTX.app_settings.window.show_graph_manager_widget = vis;
      this->setVisible(vis);
    }
  }

  this->schedule_bg_images_update();
}

nlohmann::json GraphManagerWidget::json_to() const
{
  nlohmann::json json;
  json["graph_viewer"] = this->graph_viewer->json_to();

  for (const auto &[id, pw] : this->preview_widgets)
    if (pw)
      json["frames"][id] = pw->json_to();

  const QRect g = this->geometry();
  json["window"] = {{"visible", this->isVisible()},
                    {"x", g.x()},
                    {"y", g.y()},
                    {"w", g.width()},
                    {"h", g.height()}};

  return json;
}

void GraphManagerWidget::on_apply_changes()
{
  Logger::log()->trace("GraphManagerWidget::on_apply_changes");

  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  gm->get_worker().cancel();

  std::vector<std::string> changed_graph_ids;

  for (auto &[id, graph] : gm->get_graph_nodes())
  {
    QPointF origin_out;
    QPointF size_out;
    float   angle_out = 0.f;

    if (auto *frame = this->coord_frame_widget->get_frame_ref(id))
    {
      frame->get_frame_parameter(origin_out, size_out, angle_out);

      const glm::vec2 new_origin(origin_out.x(), origin_out.y());
      const glm::vec2 new_size(size_out.x(), size_out.y());
      const bool      size_changed = (new_size != graph->get_size());
      bool graph_changed = (new_origin != graph->get_origin() || size_changed ||
                            angle_out != graph->get_rotation_angle());

      if (!graph_changed)
        continue;

      graph->set_origin(new_origin);
      graph->set_size(new_size);
      graph->set_rotation_angle(angle_out);

      auto *cfg = graph->get_config_ref();
      if (size_changed && cfg && cfg->sync_aspect_ratio_with_coordframe &&
          size_out.x() > 0.0 && size_out.y() > 0.0)
      {
        const int   long_edge = std::max(cfg->shape.x, cfg->shape.y);
        const int   min_edge = std::min(16, long_edge);
        const float ar = static_cast<float>(size_out.x() / size_out.y());
        auto snap = [min_edge](int v) { return std::max(min_edge, (v / 16) * 16); };

        glm::ivec2 new_shape = (std::abs(ar - 1.f) < 1e-4f)
                                   ? glm::ivec2(long_edge, long_edge)
                                   : ((ar >= 1.f) ? glm::ivec2(long_edge,
                                                               snap(int(long_edge / ar)))
                                                  : glm::ivec2(snap(int(long_edge * ar)),
                                                               long_edge));

        if (new_shape != cfg->shape)
        {
          GraphConfig new_cfg = *cfg;
          new_cfg.set_shape(new_shape);
          graph->change_config_values(new_cfg, /*trigger_update=*/false);
        }
      }

      changed_graph_ids.push_back(id);
    }
  }

  if (!changed_graph_ids.empty())
    gm->update(changed_graph_ids);

  this->set_is_dirty(false);
  Q_EMIT this->has_changed();
}

void GraphManagerWidget::on_new_graph_request()
{
  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  std::vector<std::string> invalid_graph_ids = gm->get_graph_order();

  QString suggestion = "graph";
  for (int k = 2; std::ranges::find(invalid_graph_ids, suggestion.toStdString()) !=
                  invalid_graph_ids.end();
       ++k)
    suggestion = QString("graph_%1").arg(k);

  StringInputDialog id_dialog("New graph",
                              "A name for the graph, its tab shows it.",
                              suggestion,
                              "Next",
                              invalid_graph_ids,
                              this);
  std::string       new_graph_id;

  if (!id_dialog.exec())
    return;
  new_graph_id = id_dialog.get_text_std_string();

  auto              config = std::make_shared<hesiod::GraphConfig>();
  GraphConfigDialog config_editor(*config, this);
  if (!config_editor.exec())
    return;

  auto graph = std::make_shared<hesiod::GraphNode>(new_graph_id, config);
  gm->add_graph_node(graph, new_graph_id);

  this->coord_frame_widget->add_frame(new_graph_id);
  this->add_graph_item(
      new_graph_id,
      QPointF(static_cast<qreal>(invalid_graph_ids.size()) * 280.0, 0.0));

  Q_EMIT this->new_graph_added();
  Q_EMIT this->has_changed();
}

void GraphManagerWidget::on_reseed(bool backward)
{
  if (auto gm = this->p_graph_manager.lock())
    gm->reseed(backward);
}

void GraphManagerWidget::populate_graph_viewer()
{
  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  const auto order = gm->get_graph_order();
  for (size_t i = 0; i < order.size(); ++i)
    this->add_graph_item(order[i], QPointF(static_cast<qreal>(i) * 280.0, 0.0));

  for (const auto &link : gm->get_links())
  {
    auto *p_from = gm->get_node(link.from);
    auto *p_to = gm->get_node(link.to);
    if (p_from && p_to)
    {
      this->graph_viewer->add_link(link.from,
                                   p_from->get_port_label(link.port_from),
                                   link.to,
                                   p_to->get_port_label(link.port_to));
    }
  }
}

void GraphManagerWidget::remove_graph_internal(const std::string &graph_id)
{
  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  this->preview_widgets.erase(graph_id);
  this->graph_viewer->erase_node(graph_id);

  if (auto it = this->node_proxies.find(graph_id); it != this->node_proxies.end())
  {
    delete it->second.data();
    this->node_proxies.erase(it);
  }

  gm->remove_graph_node(graph_id);
  this->coord_frame_widget->remove_frame(graph_id);
}

void GraphManagerWidget::reset()
{
  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  this->clear();
  this->coord_frame_widget->reset();
  this->populate_graph_viewer();
}

void GraphManagerWidget::restore_window_state()
{
  AppContext &ctx = HSD_CTX;
  const auto &saved = ctx.app_settings.window.geom_graph_manager;

  QRect geom(saved.x, saved.y, saved.w, saved.h);

  const QScreen *screen = QGuiApplication::screenAt(geom.center());
  if (!screen)
    screen = QGuiApplication::primaryScreen();

  if (screen)
  {
    const QRect available = screen->availableGeometry();

    if (geom.width() < 320 || geom.height() < 240)
    {
      const int w = std::min(1024, available.width());
      const int h = std::min(768, available.height());
      geom = QRect(available.x() + (available.width() - w) / 2,
                   available.y() + (available.height() - h) / 2,
                   w,
                   h);
    }
    else
    {
      geom.setSize(geom.size().boundedTo(available.size()));
      geom.moveLeft(std::clamp(geom.left(),
                               available.left(),
                               available.right() - geom.width() + 1));
      geom.moveTop(std::clamp(geom.top(),
                              available.top(),
                              available.bottom() - geom.height() + 1));
    }
  }

  this->setGeometry(geom);
}

void GraphManagerWidget::save_window_state() const
{
  AppContext &ctx = HSD_CTX;
  QRect       geom = this->geometry();
  ctx.app_settings.window.geom_graph_manager.x = geom.x();
  ctx.app_settings.window.geom_graph_manager.y = geom.y();
  ctx.app_settings.window.geom_graph_manager.w = geom.width();
  ctx.app_settings.window.geom_graph_manager.h = geom.height();
}

void GraphManagerWidget::schedule_bg_images_update()
{
  if (!this->isVisible())
  {
    this->bg_images_dirty = true;
    return;
  }

  if (this->bg_update_timer && !this->bg_update_timer->isActive())
    this->bg_update_timer->start();
}

void GraphManagerWidget::set_is_dirty(bool new_is_dirty)
{
  this->is_dirty = new_is_dirty;
  if (this->apply_button)
    this->apply_button->setEnabled(this->is_dirty);
  this->update();
}

void GraphManagerWidget::showEvent(QShowEvent *event)
{
  QWidget::showEvent(event);
  this->restore_window_state();

  if (this->bg_images_dirty)
  {
    this->bg_images_dirty = false;
    this->update_all_bg_images();
  }
}

void GraphManagerWidget::setup_reset_actions()
{
  const std::vector<std::pair<QString, QString>> labels = {{"Location", "Alt+L"},
                                                           {"Rotation", "Alt+R"},
                                                           {"Scale", "Alt+S"}};
  for (int k = 0; k < 3; k++)
  {
    auto *action = new QAction(labels[k].first, this);
    action->setShortcut(QKeySequence(labels[k].second));
    action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    this->addAction(action);
    this->reset_actions.push_back(action);

    this->connect(action,
                  &QAction::triggered,
                  this,
                  [this, k]()
                  {
                    std::vector<std::string> selected = this->coord_frame_widget
                                                            ->get_selected_frame_ids();
                    if (selected.empty())
                      selected = this->graph_viewer->get_selected_node_ids();

                    for (const auto &gid : selected)
                    {
                      FrameItem *frame = this->coord_frame_widget->get_frame_ref(gid);
                      if (!frame || frame->is_locked())
                        continue;

                      if (k == 0)
                        frame->set_origin(QPointF(0.0, 0.0));
                      else if (k == 1)
                        frame->set_angle(0.f);
                      else
                        frame->set_size(QPointF(1.0, 1.0));
                    }
                  });
  }
}

void GraphManagerWidget::delete_graph(const std::string &graph_id)
{
  Logger::log()->trace("GraphManagerWidget::delete_graph: {}", graph_id);
  this->handle_deletion_request({graph_id}, {});
}

void GraphManagerWidget::update_all_bg_images()
{
  Logger::log()->trace("GraphManagerWidget::update_all_bg_images");

  this->bg_images_dirty = false;

  float global_min = std::numeric_limits<float>::max();
  float global_max = std::numeric_limits<float>::lowest();
  std::unordered_map<std::string, hmap::Array> sampled_arrays;

  // single readback pass: sample each VirtualArray once and compute global range
  for (const auto &[id, pw] : this->preview_widgets)
  {
    if (!pw)
      continue;

    hmap::Array arr;
    float       vmin = 0.f;
    float       vmax = 0.f;

    if (pw->sample_elevation_array(arr, vmin, vmax))
    {
      global_min = std::min(global_min, vmin);
      global_max = std::max(global_max, vmax);
      sampled_arrays.emplace(id, std::move(arr));
    }
  }

  if (global_min > global_max)
  {
    global_min = 0.f;
    global_max = 1.f;
  }

  Logger::log()->trace("GraphManagerWidget::update_all_bg_images: global_min={}, "
                       "global_max={}",
                       global_min,
                       global_max);

  for (const auto &[id, pw] : this->preview_widgets)
  {
    if (!pw)
      continue;

    auto               it = sampled_arrays.find(id);
    const hmap::Array *cached = (it != sampled_arrays.end()) ? &it->second : nullptr;
    pw->update_bg_image(global_min, global_max, cached);
  }
}

void GraphManagerWidget::update_combobox(const std::string &graph_id)
{
  Logger::log()->trace("GraphManagerWidget::update_combobox: {}", graph_id);

  auto it = this->preview_widgets.find(graph_id);
  if (it != this->preview_widgets.end() && it->second)
    it->second->update_combobox();
}

} // namespace hesiod

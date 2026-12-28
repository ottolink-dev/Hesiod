/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <format>

#include <stdexcept>
#include <typeinfo>

#include <QCoreApplication>
#include <QMenu>
#include <QPainter>

#include "highmap/colorize.hpp"
#include "highmap/geometry/cloud.hpp"
#include "highmap/geometry/path.hpp"
#include "highmap/texture.hpp"
#include "highmap/world/flora/forest.hpp"
#include "highmap/world/rocks/rock_field.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/graph/data_preview.hpp"
#include "hesiod/gui/widgets/shell/menu_chrome.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/biomes/virtual_biome_field.hpp"
#include "hesiod/profiling.hpp"

namespace hesiod
{

DataPreview::DataPreview(std::weak_ptr<BaseNode> model, QWidget *parent)
    : QLabel(parent), model(model)
{
  auto p_model = this->model.lock();
  if (!p_model)
    throw std::invalid_argument("DataPreview::DataPreview: p_model_node is nullptr");

  Logger::log()->trace("DataPreview::DataPreview, node {}({})",
                       p_model->get_label(),
                       p_model->get_id());

  AppContext &ctx = HSD_CTX;
  auto        shape = glm::ivec2(ctx.app_settings.node_editor.preview_w,
                          ctx.app_settings.node_editor.preview_h);

  this->setFixedSize(QSize(shape.x, shape.y));
  this->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  this->setFrameStyle(QFrame::NoFrame);
  this->setStyleSheet("QLabel { background-color : gray; }");

  // Select first output, or fallback to first port
  this->preview_port_index = 0;
  for (int k = 0; k < p_model->get_nports(); ++k)
    if (p_model->get_port_label(k) != "" &&
        p_model->get_port_type(k) == gnode::PortType::OUT)
    {
      this->preview_port_index = k;
      break;
    }

  this->update_preview();
}

void DataPreview::clear_preview()
{
  HSD_PROFILE_ZONE("DataPreview::clear_preview");
  AppContext &ctx = HSD_CTX;
  const auto  shape = glm::ivec2(ctx.app_settings.node_editor.preview_w,
                                ctx.app_settings.node_editor.preview_h);

  QImage image = QImage(shape.x, shape.y, QImage::Format_Grayscale8);
  image.fill(Qt::transparent);

  this->preview_pixmap = QPixmap::fromImage(image);
  this->setPixmap(this->preview_pixmap);
  this->update();
}

void DataPreview::dim_preview()
{
  HSD_PROFILE_ZONE("DataPreview::dim_preview");
  if (this->preview_pixmap.isNull())
    return;

  QPixmap dimmed(this->preview_pixmap.size());
  dimmed.fill(Qt::transparent);

  QPainter painter(&dimmed);
  painter.setOpacity(0.35f);
  painter.drawPixmap(0, 0, this->preview_pixmap);
  painter.end();

  this->setPixmap(dimmed);
}

void DataPreview::contextMenuEvent(QContextMenuEvent *event)
{
  auto p_model = this->model.lock();
  if (!p_model)
  {
    Logger::log()->error("DataPreview::contextMenuEvent: p_model_node is nullptr");
    return;
  }

  HsdMenu context_menu("Preview", this);
  context_menu.addSection("Preview type");

  for (auto &[label, type] : preview_type_map)
  {
    QAction *action = context_menu.addAction(QString::fromStdString(label));
    action->setCheckable(true);
    if (type == preview_type)
      action->setChecked(true);
  }

  context_menu.addSection("Data");
  for (int k = 0; k < p_model->get_nports(); ++k)
  {
    const std::string caption = p_model->get_port_label(k);
    QAction          *action = context_menu.addAction(QString::fromStdString(caption));
    action->setCheckable(true);
    if (k == preview_port_index)
      action->setChecked(true);
  }

  if (QAction *selected = context_menu.exec(event->globalPos()))
  {
    const std::string label = selected->text().toStdString();

    // Preview type
    if (auto it = preview_type_map.find(label); it != preview_type_map.end())
    {
      preview_type = it->second;
      update_preview();
      return;
    }

    // Port selection
    for (int k = 0; k < p_model->get_nports(); ++k)
      if (p_model->get_port_label(k) == label)
      {
        preview_port_index = k;
        update_preview();
        return;
      }
  }
}

void DataPreview::mousePressEvent(QMouseEvent *event)
{
  if (event->button() == Qt::RightButton)
  {
    event->accept();
    return;
  }

  QLabel::mousePressEvent(event);
}

const QPixmap &DataPreview::get_preview_pixmap() const { return this->preview_pixmap; }

void DataPreview::update_preview()
{
  HSD_PROFILE_ZONE("DataPreview::update_preview");
  auto p_model = this->model.lock();
  if (!p_model)
  {
    Logger::log()->error("DataPreview::update_preview: p_model_node is nullptr");
    return;
  }

  void             *blind_ptr = p_model->get_value_ref_void(preview_port_index);
  const std::string data_type = p_model->get_data_type(preview_port_index);

  AppContext &ctx = HSD_CTX;
  auto        shape = glm::ivec2(ctx.app_settings.node_editor.preview_w,
                          ctx.app_settings.node_editor.preview_h);

  // adjust aspect ratio
  const glm::ivec2 &data_shape = p_model->cfg().shape;

  float aspect_ratio = static_cast<float>(data_shape.x) /
                       static_cast<float>(data_shape.y);

  shape.y = static_cast<int>(shape.x / aspect_ratio);

  HSD_PROFILE_TEXT(
      std::format("type={} node={} port={} source={}x{} preview={}x{} mode={}",
                  p_model->get_node_type(),
                  p_model->get_id(),
                  preview_port_index,
                  data_shape.x,
                  data_shape.y,
                  shape.x,
                  shape.y,
                  static_cast<int>(preview_type)));
  Logger::log()->trace("DataPreview::update_preview, data_type: {}", data_type);

  QImage::Format       img_format = QImage::Format_Grayscale8;
  std::vector<uint8_t> img;

  auto build_colored_array =
      [&](hmap::Array &array, hmap::Cmap cmap, bool normalize = true)
  {
    const float minv = array.min();
    const float maxv = array.max();
    return hmap::colorize(array, minv, maxv, cmap, normalize).to_img_8bit();
  };

  if (blind_ptr)
  {
    HSD_PROFILE_ZONE("DataPreview::prepare_image");
    // ---- Heightmap or Array ----
    if (data_type == typeid(hmap::VirtualArray).name() ||
        data_type == typeid(hmap::Array).name())
    {
      hmap::Array array;

      if (data_type == typeid(hmap::VirtualArray).name())
      {
        const hmap::VirtualArray *p_va = static_cast<const hmap::VirtualArray *>(
            blind_ptr);
        if (p_va)
        {
          HSD_PROFILE_ZONE("DataPreview::to_array");
          array = p_va->to_array(shape, p_model->cfg().cm_cpu);
        }
        else
          Logger::log()->error("DataPreview::update_preview: VirtualArray nullptr");
      }
      else
      {
        const hmap::Array *p_a = static_cast<const hmap::Array *>(blind_ptr);
        if (p_a)
        {
          HSD_PROFILE_ZONE("DataPreview::resample_array");
          array = p_a->resample_to_shape_nearest(shape);
        }
        else
          Logger::log()->error("DataPreview::update_preview: Array nullptr");
      }

      {
        HSD_PROFILE_ZONE("DataPreview::colorize");
        switch (preview_type)
        {
        case PreviewType::GRAYSCALE:
          img = hmap::colorize_grayscale(array).to_img_8bit();
          img_format = QImage::Format_Grayscale8;
          break;
        case PreviewType::MAGMA:
          img = build_colored_array(array, hmap::Cmap::MAGMA);
          img_format = QImage::Format_RGB888;
          break;
        case PreviewType::TERRAIN:
          img = build_colored_array(array, hmap::Cmap::TERRAIN);
          img_format = QImage::Format_RGB888;
          break;
        case PreviewType::HISTOGRAM:
          img = hmap::colorize_histogram(array).to_img_8bit();
          img_format = QImage::Format_Grayscale8;
          break;
        case PreviewType::SLOPE_ELEVATION_HEATMAP:
          img = hmap::colorize_slope_height_heatmap(array, hmap::Cmap::HOT).to_img_8bit();
          img_format = QImage::Format_RGB888;
          break;
        }
      }
    }
    // ---- Texture ----
    else if (data_type == typeid(hmap::VirtualTexture).name())
    {
      const hmap::VirtualTexture *p_h = static_cast<const hmap::VirtualTexture *>(
          blind_ptr);
      if (p_h)
      {
        HSD_PROFILE_ZONE("DataPreview::texture_to_image");
        img = p_h->to_img_8bit(shape, p_model->cfg().cm_cpu);
        img_format = QImage::Format_RGBA8888;
      }
      else
        Logger::log()->error("DataPreview::update_preview: VirtualTexture nullptr");
    }
    // ---- Cloud ----
    else if (data_type == typeid(hmap::Cloud).name())
    {
      const hmap::Cloud *p_cloud = static_cast<const hmap::Cloud *>(blind_ptr);
      if (p_cloud && p_cloud->size() > 0)
      {
        hmap::Array array(shape);
        p_cloud->to_array(array);
        img = build_colored_array(array, hmap::Cmap::MAGMA, /* normalize */ false);
        img_format = QImage::Format_RGB888;
      }
      else
        Logger::log()->error("DataPreview::update_preview: Cloud nullptr or empty");
    }
    // ---- Path ----
    else if (data_type == typeid(hmap::Path).name())
    {
      const hmap::Path *p_path = static_cast<const hmap::Path *>(blind_ptr);
      if (p_path && p_path->size() > 0)
      {
        hmap::Array array(shape);
        hmap::Path  path = *p_path;
        path.remap_values(0.1f, 1.f);
        path.to_array(array);
        img = build_colored_array(array, hmap::Cmap::MAGMA, /* normalize */ false);
        img_format = QImage::Format_RGB888;
      }
      else
        Logger::log()->error("DataPreview::update_preview: Path nullptr or empty");
    }
    // ---- Forest ----
    else if (data_type == typeid(hmap::Forest).name())
    {
      const hmap::Forest *p_forest = static_cast<const hmap::Forest *>(blind_ptr);
      if (p_forest && p_forest->size() > 0)
      {
        img = p_forest->to_img_8bit(shape);
        img_format = QImage::Format_RGB888;
      }
      else
        Logger::log()->error("DataPreview::update_preview: Forest nullptr or empty");
    }
    // ---- RockField ----
    else if (data_type == typeid(hmap::RockField).name())
    {
      const hmap::RockField *p_rocks = static_cast<const hmap::RockField *>(blind_ptr);
      if (p_rocks && p_rocks->size() > 0)
      {
        img = p_rocks->to_img_8bit(shape);
        img_format = QImage::Format_RGB888;
      }
      else
        Logger::log()->error("DataPreview::update_preview: RockField nullptr or empty");
    }
    // ---- VirtualBiomeField ----
    else if (data_type == typeid(VirtualBiomeField).name())
    {
      const VirtualBiomeField *p_bf = static_cast<const VirtualBiomeField *>(blind_ptr);
      if (p_bf && !p_bf->empty())
      {
        img = p_bf->to_preview_img_8bit(shape, p_model->cfg().cm_cpu);
        img_format = QImage::Format_RGB888;
      }
      else
        Logger::log()->error(
            "DataPreview::update_preview: VirtualBiomeField nullptr or empty");
    }
  }

  // ---- Build final QImage safely (copying data) ----

  QImage image;

  {
    HSD_PROFILE_ZONE("DataPreview::copy_image");
    if (!img.empty())
    {
      size_t nchannels = (img_format == QImage::Format_Grayscale8) ? 1
                         : (img_format == QImage::Format_RGB888)   ? 3
                                                                   : 4;

      if (img.size() != shape.x * shape.y * nchannels)
      {
        Logger::log()->critical(
            "DataPreview::update_preview: inconsistent image buffer size");
        throw std::runtime_error("DataPreview::update_preview: inconsistent buffer size");
      }

      // Copy buffer to QImage that owns its data
      image = QImage(shape.x, shape.y, img_format);
      std::memcpy(image.bits(), img.data(), img.size());
    }
    else
    {
      image = QImage(shape.x, shape.y, img_format);
      image.fill(Qt::transparent);
    }
  }
  {
    HSD_PROFILE_ZONE("DataPreview::pixmap_and_border");
    image = image.mirrored(false, true); // (horizontal, vertical)

    // ---- Draw border ----
    preview_pixmap = QPixmap::fromImage(image);
    {
      QPainter painter(&preview_pixmap);
      QPen     pen(Qt::black);
      pen.setWidth(1);
      painter.setPen(pen);
      painter.drawRect(0, 0, preview_pixmap.width() - 1, preview_pixmap.height() - 1);
    }
  }
  this->setPixmap(this->preview_pixmap);
  this->update();
}

} // namespace hesiod

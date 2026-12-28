/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <filesystem>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPushButton>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include "hesiod/gui/widgets/biomes/biome_texture_editor_widget.hpp"
#include "hesiod/model/biomes/virtual_biome_field.hpp"
#include "hesiod/model/constants/color_gradient.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

namespace
{

constexpr const char *A_OVERRIDES_JSON = "overrides_json";
constexpr const char *P_BIOME_FIELD = "biome_field";

class DroppableLayerRow : public QFrame
{
public:
  std::function<void(const std::string &)> on_image_dropped;

  explicit DroppableLayerRow(QWidget *parent = nullptr) : QFrame(parent)
  {
    this->setFrameShape(QFrame::StyledPanel);
    this->setAcceptDrops(true);
  }

protected:
  void dragEnterEvent(QDragEnterEvent *event) override
  {
    if (event->mimeData()->hasUrls())
    {
      for (const QUrl &url : event->mimeData()->urls())
      {
        if (url.isLocalFile())
        {
          event->acceptProposedAction();
          return;
        }
      }
    }
    QFrame::dragEnterEvent(event);
  }

  void dropEvent(QDropEvent *event) override
  {
    if (event->mimeData()->hasUrls())
    {
      for (const QUrl &url : event->mimeData()->urls())
      {
        if (url.isLocalFile() && this->on_image_dropped)
        {
          this->on_image_dropped(url.toLocalFile().toStdString());
          event->acceptProposedAction();
          return;
        }
      }
    }
    QFrame::dropEvent(event);
  }
};

void clear_layout(QLayout *layout)
{
  if (!layout)
    return;

  while (QLayoutItem *item = layout->takeAt(0))
  {
    if (QWidget *w = item->widget())
      w->deleteLater();
    else if (QLayout *sub = item->layout())
      clear_layout(sub);
    delete item;
  }
}

void apply_gradient_preset(const std::string &preset_name, BiomeSurfaceStyle &style)
{
  style.gradient_preset = preset_name;

  const auto presets = ColorGradientManager::get_instance().get_as_attr_presets();
  for (const auto &p : presets)
  {
    if (p.name != preset_name)
      continue;

    style.gradient_stops.clear();
    for (const auto &stop : p.stops)
    {
      style.gradient_stops.push_back(
          BiomeGradientStop{stop.position,
                            {stop.color[0], stop.color[1], stop.color[2]}});
    }
    break;
  }
}

} // namespace

// --- Static predicates

bool BiomeTextureEditorWidget::is_needed(const BaseNode &node)
{
  return node.get_meta_group().current().find(A_OVERRIDES_JSON) != nullptr;
}

bool BiomeTextureEditorWidget::is_hidden_attribute(const std::string &key)
{
  return key == A_OVERRIDES_JSON;
}

// --- Construction

BiomeTextureEditorWidget::BiomeTextureEditorWidget(NodeResolver resolver_,
                                                   QWidget     *parent)
    : QWidget(parent), resolver(std::move(resolver_))
{
  this->setup_layout();
  this->sync_from_model();
}

void BiomeTextureEditorWidget::setup_layout()
{
  auto *root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 4);
  root->setSpacing(6);

  auto *header = new QHBoxLayout;
  header->setContentsMargins(0, 0, 0, 0);
  header->setSpacing(4);

  auto *title = new QLabel("Biome Layers", this);
  QFont f = title->font();
  f.setBold(true);
  title->setFont(f);

  this->expose_all_btn = new QPushButton("Expose All Ports", this);
  this->expose_all_btn->setToolTip(
      "Expose a VirtualTexture override input port for every connected biome");

  header->addWidget(title);
  header->addStretch();
  header->addWidget(this->expose_all_btn);
  root->addLayout(header);

  this->rows_layout = new QVBoxLayout;
  this->rows_layout->setContentsMargins(0, 0, 0, 0);
  this->rows_layout->setSpacing(4);
  root->addLayout(this->rows_layout);

  this->connect(this->expose_all_btn,
                &QPushButton::clicked,
                this,
                [this]()
                {
                  BaseNode *p_node = this->resolver ? this->resolver() : nullptr;
                  if (!p_node)
                    return;

                  const auto *p_bf = p_node->get_value_ref<VirtualBiomeField>(
                      P_BIOME_FIELD);
                  if (!p_bf || p_bf->empty())
                    return;

                  for (const auto &entry : p_bf->entries)
                    this->current_overrides.overrides[entry.id].expose_port = true;

                  this->commit_overrides(true);
                  this->rebuild_layer_rows();
                });
}

void BiomeTextureEditorWidget::sync_from_model()
{
  BaseNode *p_node = this->resolver ? this->resolver() : nullptr;
  if (!p_node)
    return;

  this->syncing_ui = true;
  this->current_overrides = biome_texture_overrides_from_string(
      p_node->val<std::string>(A_OVERRIDES_JSON));
  this->rebuild_layer_rows();
  this->syncing_ui = false;
}

void BiomeTextureEditorWidget::commit_overrides(bool emit_undo_wrap)
{
  if (this->syncing_ui)
    return;

  BaseNode *p_node = this->resolver ? this->resolver() : nullptr;
  if (!p_node)
    return;

  auto *p_attr = p_node->get_meta_group().current().find(A_OVERRIDES_JSON);
  if (!p_attr)
    return;

  auto *p_str = p_attr->try_cast<meta::Attribute<std::string>>();
  if (!p_str)
    return;

  if (emit_undo_wrap)
    Q_EMIT this->edit_started();

  p_str->set_value(biome_texture_overrides_to_string(this->current_overrides));

  if (auto *p_btex = dynamic_cast<BiomeTextureNode *>(p_node))
    p_btex->sync_override_ports();

  Q_EMIT this->value_changed();

  if (emit_undo_wrap)
    Q_EMIT this->edit_ended();
}

void BiomeTextureEditorWidget::rebuild_layer_rows()
{
  clear_layout(this->rows_layout);

  BaseNode *p_node = this->resolver ? this->resolver() : nullptr;
  if (!p_node)
    return;

  const auto *p_bf = p_node->get_value_ref<VirtualBiomeField>(P_BIOME_FIELD);
  if (!p_bf || p_bf->empty())
  {
    auto *hint = new QLabel("Connect a BiomeMap to 'biome_field' to configure layers.",
                            this);
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #949495; font-size: 11px;");
    this->rows_layout->addWidget(hint);
    return;
  }

  const auto gradient_presets = ColorGradientManager::get_instance()
                                    .get_as_attr_presets();

  for (const auto &entry : p_bf->entries)
  {
    const std::string biome_id = entry.id;
    const auto        it = this->current_overrides.overrides.find(biome_id);
    const bool        has_override = (it != this->current_overrides.overrides.end() &&
                               it->second.use_override);
    const bool        expose_port = (it != this->current_overrides.overrides.end() &&
                              it->second.expose_port);
    const bool        is_solo = (this->current_overrides.solo_biome_id == biome_id);
    const BiomeSurfaceStyle effective = has_override ? it->second.surface : entry.surface;

    auto *row_frame = new DroppableLayerRow(this);
    auto *row_vbox = new QVBoxLayout(row_frame);
    row_vbox->setContentsMargins(6, 4, 6, 4);
    row_vbox->setSpacing(4);

    // drag-and-drop PNG onto row
    row_frame->on_image_dropped = [this, biome_id, effective](const std::string &path)
    {
      auto &ov = this->current_overrides.overrides[biome_id];
      if (!ov.use_override)
        ov.surface = effective;
      ov.use_override = true;
      ov.surface.mode = BiomeSurfaceMode::TEXTURE;
      ov.surface.image_path = path;
      this->expanded_biome_id = biome_id;
      this->commit_overrides(true);
      this->rebuild_layer_rows();
    };

    // --- Header line
    auto *top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(4);

    const bool is_expanded = (this->expanded_biome_id == biome_id);

    auto *expand_btn = new QToolButton(row_frame);
    expand_btn->setText(is_expanded ? "▾" : "▸");
    expand_btn->setAutoRaise(true);
    expand_btn->setFixedWidth(18);

    auto *dot = new QLabel(row_frame);
    dot->setFixedSize(10, 10);
    dot->setStyleSheet(
        QString("background-color: rgb(%1,%2,%3); border-radius: 5px;")
            .arg(static_cast<int>(std::clamp(entry.display_color.r, 0.0f, 1.0f) * 255.0f))
            .arg(static_cast<int>(std::clamp(entry.display_color.g, 0.0f, 1.0f) * 255.0f))
            .arg(static_cast<int>(std::clamp(entry.display_color.b, 0.0f, 1.0f) *
                                  255.0f)));

    QString label_txt = QString::fromStdString(entry.label);
    if (has_override)
      label_txt += " *";
    auto *name_lbl = new QLabel(label_txt, row_frame);
    name_lbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto *mode_combo = new QComboBox(row_frame);
    mode_combo->addItem("Palette", static_cast<int>(BiomeSurfaceMode::PALETTE));
    mode_combo->addItem("Gradient", static_cast<int>(BiomeSurfaceMode::GRADIENT));
    mode_combo->addItem("PNG", static_cast<int>(BiomeSurfaceMode::TEXTURE));
    mode_combo->setCurrentIndex(static_cast<int>(effective.mode));
    mode_combo->setFixedWidth(78);

    auto *solo_btn = new QToolButton(row_frame);
    solo_btn->setText("S");
    solo_btn->setCheckable(true);
    solo_btn->setChecked(is_solo);
    solo_btn->setToolTip("Solo this biome layer in preview");
    solo_btn->setFixedWidth(22);

    auto *port_btn = new QToolButton(row_frame);
    port_btn->setText("Port");
    port_btn->setCheckable(true);
    port_btn->setChecked(expose_port);
    port_btn->setToolTip("Expose a VirtualTexture input port to override this biome");

    top->addWidget(expand_btn);
    top->addWidget(dot);
    top->addWidget(name_lbl, 1);
    top->addWidget(mode_combo);
    top->addWidget(solo_btn);
    top->addWidget(port_btn);
    row_vbox->addLayout(top);

    // wire header controls
    this->connect(expand_btn,
                  &QToolButton::clicked,
                  this,
                  [this, biome_id]()
                  {
                    this->expanded_biome_id = (this->expanded_biome_id == biome_id)
                                                  ? ""
                                                  : biome_id;
                    this->rebuild_layer_rows();
                  });

    this->connect(mode_combo,
                  &QComboBox::currentIndexChanged,
                  this,
                  [this, biome_id, effective, mode_combo](int idx)
                  {
                    auto &ov = this->current_overrides.overrides[biome_id];
                    if (!ov.use_override)
                      ov.surface = effective;
                    ov.use_override = true;
                    ov.surface.mode = static_cast<BiomeSurfaceMode>(
                        mode_combo->itemData(idx).toInt());
                    this->expanded_biome_id = biome_id;
                    this->commit_overrides(true);
                    this->rebuild_layer_rows();
                  });

    this->connect(solo_btn,
                  &QToolButton::toggled,
                  this,
                  [this, biome_id](bool checked)
                  {
                    this->current_overrides.solo_biome_id = checked ? biome_id : "";
                    this->commit_overrides(true);
                    this->rebuild_layer_rows();
                  });

    this->connect(port_btn,
                  &QToolButton::toggled,
                  this,
                  [this, biome_id](bool checked)
                  {
                    this->current_overrides.overrides[biome_id].expose_port = checked;
                    this->commit_overrides(true);
                    this->rebuild_layer_rows();
                  });

    // --- Expanded detail panel
    if (is_expanded)
    {
      if (effective.mode == BiomeSurfaceMode::GRADIENT)
      {
        auto *preset_row = new QHBoxLayout;
        auto *preset_combo = new QComboBox(row_frame);
        preset_combo->addItem("(Default Biome Gradient)");
        int current_preset_idx = 0;
        for (size_t pi = 0; pi < gradient_presets.size(); ++pi)
        {
          preset_combo->addItem(QString::fromStdString(gradient_presets[pi].name));
          if (gradient_presets[pi].name == effective.gradient_preset)
            current_preset_idx = static_cast<int>(pi) + 1;
        }
        preset_combo->setCurrentIndex(current_preset_idx);
        preset_row->addWidget(new QLabel("Preset:", row_frame));
        preset_row->addWidget(preset_combo, 1);
        row_vbox->addLayout(preset_row);

        auto *drv_row = new QHBoxLayout;
        auto *drv_combo = new QComboBox(row_frame);
        drv_combo->addItem("Elevation", static_cast<int>(BiomeGradientDriver::ELEVATION));
        drv_combo->addItem("Slope", static_cast<int>(BiomeGradientDriver::SLOPE));
        drv_combo->addItem("Custom Port", static_cast<int>(BiomeGradientDriver::CUSTOM));
        drv_combo->setCurrentIndex(static_cast<int>(effective.gradient_driver));

        auto *rev_chk = new QCheckBox("Reverse", row_frame);
        rev_chk->setChecked(effective.gradient_reverse);

        drv_row->addWidget(new QLabel("Driver:", row_frame));
        drv_row->addWidget(drv_combo, 1);
        drv_row->addWidget(rev_chk);
        row_vbox->addLayout(drv_row);

        this->connect(preset_combo,
                      &QComboBox::currentIndexChanged,
                      this,
                      [this, biome_id, effective, preset_combo](int idx)
                      {
                        auto &ov = this->current_overrides.overrides[biome_id];
                        if (!ov.use_override)
                          ov.surface = effective;
                        ov.use_override = true;
                        if (idx == 0)
                        {
                          ov.surface.gradient_preset.clear();
                          ov.surface.gradient_stops.clear();
                        }
                        else
                        {
                          apply_gradient_preset(preset_combo->itemText(idx).toStdString(),
                                                ov.surface);
                        }
                        this->commit_overrides(true);
                      });

        this->connect(drv_combo,
                      &QComboBox::currentIndexChanged,
                      this,
                      [this, biome_id, effective, drv_combo](int idx)
                      {
                        auto &ov = this->current_overrides.overrides[biome_id];
                        if (!ov.use_override)
                          ov.surface = effective;
                        ov.use_override = true;
                        ov.surface.gradient_driver = static_cast<BiomeGradientDriver>(
                            drv_combo->itemData(idx).toInt());
                        this->commit_overrides(true);
                      });

        this->connect(rev_chk,
                      &QCheckBox::toggled,
                      this,
                      [this, biome_id, effective](bool checked)
                      {
                        auto &ov = this->current_overrides.overrides[biome_id];
                        if (!ov.use_override)
                          ov.surface = effective;
                        ov.use_override = true;
                        ov.surface.gradient_reverse = checked;
                        this->commit_overrides(true);
                      });
      }
      else if (effective.mode == BiomeSurfaceMode::TEXTURE)
      {
        auto *file_row = new QHBoxLayout;
        auto *path_edit = new QLineEdit(QString::fromStdString(effective.image_path),
                                        row_frame);
        path_edit->setPlaceholderText("Drop PNG here or browse...");
        auto *browse_btn = new QPushButton("Browse...", row_frame);
        file_row->addWidget(path_edit, 1);
        file_row->addWidget(browse_btn);
        row_vbox->addLayout(file_row);

        auto *map_row = new QHBoxLayout;
        auto *map_combo = new QComboBox(row_frame);
        map_combo->addItem("Tile", static_cast<int>(BiomeTextureMapping::TILE));
        map_combo->addItem("Stretch", static_cast<int>(BiomeTextureMapping::STRETCH));
        map_combo->addItem("Quilt", static_cast<int>(BiomeTextureMapping::QUILT));
        map_combo->setCurrentIndex(static_cast<int>(effective.texture_mapping));

        auto *scale_spin = new QDoubleSpinBox(row_frame);
        scale_spin->setRange(0.1, 64.0);
        scale_spin->setSingleStep(0.5);
        scale_spin->setValue(effective.uv_scale);

        map_row->addWidget(new QLabel("Map:", row_frame));
        map_row->addWidget(map_combo);
        map_row->addWidget(new QLabel("Scale:", row_frame));
        map_row->addWidget(scale_spin);
        row_vbox->addLayout(map_row);

        this->connect(browse_btn,
                      &QPushButton::clicked,
                      this,
                      [this, biome_id, effective]()
                      {
                        QString fname = QFileDialog::getOpenFileName(
                            this,
                            "Select Biome Texture",
                            "",
                            "Images (*.png *.jpg *.jpeg *.tif *.tiff *.bmp)");
                        if (fname.isEmpty())
                          return;

                        auto &ov = this->current_overrides.overrides[biome_id];
                        if (!ov.use_override)
                          ov.surface = effective;
                        ov.use_override = true;
                        ov.surface.image_path = fname.toStdString();
                        this->commit_overrides(true);
                        this->rebuild_layer_rows();
                      });

        this->connect(path_edit,
                      &QLineEdit::editingFinished,
                      this,
                      [this, biome_id, effective, path_edit]()
                      {
                        auto &ov = this->current_overrides.overrides[biome_id];
                        if (!ov.use_override)
                          ov.surface = effective;
                        ov.use_override = true;
                        ov.surface.image_path = path_edit->text().toStdString();
                        this->commit_overrides(true);
                      });

        this->connect(map_combo,
                      &QComboBox::currentIndexChanged,
                      this,
                      [this, biome_id, effective, map_combo](int idx)
                      {
                        auto &ov = this->current_overrides.overrides[biome_id];
                        if (!ov.use_override)
                          ov.surface = effective;
                        ov.use_override = true;
                        ov.surface.texture_mapping = static_cast<BiomeTextureMapping>(
                            map_combo->itemData(idx).toInt());
                        this->commit_overrides(true);
                      });

        this->connect(scale_spin,
                      QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                      this,
                      [this, biome_id, effective](double val)
                      {
                        auto &ov = this->current_overrides.overrides[biome_id];
                        if (!ov.use_override)
                          ov.surface = effective;
                        ov.use_override = true;
                        ov.surface.uv_scale = static_cast<float>(val);
                        this->commit_overrides(true);
                      });
      }

      // Blend bias + Reset override row
      auto *foot_row = new QHBoxLayout;
      auto *bias_spin = new QDoubleSpinBox(row_frame);
      bias_spin->setRange(-1.0, 1.0);
      bias_spin->setSingleStep(0.05);
      bias_spin->setValue(effective.blend_height_bias);

      foot_row->addWidget(new QLabel("Height Bias:", row_frame));
      foot_row->addWidget(bias_spin);
      foot_row->addStretch();

      if (has_override)
      {
        auto *reset_btn = new QPushButton("Reset", row_frame);
        foot_row->addWidget(reset_btn);
        this->connect(reset_btn,
                      &QPushButton::clicked,
                      this,
                      [this, biome_id]()
                      {
                        auto it_ov = this->current_overrides.overrides.find(biome_id);
                        if (it_ov != this->current_overrides.overrides.end())
                          it_ov->second.use_override = false;
                        this->commit_overrides(true);
                        this->rebuild_layer_rows();
                      });
      }

      row_vbox->addLayout(foot_row);

      this->connect(bias_spin,
                    QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                    this,
                    [this, biome_id, effective](double val)
                    {
                      auto &ov = this->current_overrides.overrides[biome_id];
                      if (!ov.use_override)
                        ov.surface = effective;
                      ov.use_override = true;
                      ov.surface.blend_height_bias = static_cast<float>(val);
                      this->commit_overrides(true);
                    });
    }

    this->rows_layout->addWidget(row_frame);
  }
}

} // namespace hesiod

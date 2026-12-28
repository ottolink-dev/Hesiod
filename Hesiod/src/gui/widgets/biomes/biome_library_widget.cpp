/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <set>
#include <sstream>

#include <QCloseEvent>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDrag>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/biomes/biome_library_widget.hpp"
#include "hesiod/gui/widgets/biomes/biome_lut_canvas.hpp"
#include "hesiod/gui/widgets/biomes/biome_swatch_preview.hpp"
#include "hesiod/gui/widgets/controls/color_swatch.hpp"
#include "hesiod/gui/widgets/dialogs/color_picker_dialog.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/biomes/biome_library_manager.hpp"
#include "hesiod/model/constants/color_gradient.hpp"

namespace hesiod
{

namespace
{

constexpr const char *ROLE_LABELS[7] = {
    "Base",
    "Dry",
    "Subsoil",
    "Sediment",
    "Cliff",
    "Ridge",
    "Cover",
};

QColor glm_to_qcolor(const glm::vec3 &c)
{
  return QColor(static_cast<int>(std::clamp(c.r, 0.0f, 1.0f) * 255.0f),
                static_cast<int>(std::clamp(c.g, 0.0f, 1.0f) * 255.0f),
                static_cast<int>(std::clamp(c.b, 0.0f, 1.0f) * 255.0f));
}

glm::vec3 qcolor_to_glm(const QColor &c) { return {c.redF(), c.greenF(), c.blueF()}; }

glm::vec3 &role_color_ref(hmap::BiomeColors &colors, int role_index)
{
  switch (role_index)
  {
  case 0:
    return colors.base;
  case 1:
    return colors.dry;
  case 2:
    return colors.subsoil;
  case 3:
    return colors.sediment;
  case 4:
    return colors.cliff;
  case 5:
    return colors.ridge;
  default:
    return colors.cover;
  }
}

QIcon make_biome_strip_icon(const BiomeRecord &rec)
{
  constexpr int w = 42;
  constexpr int h = 14;
  QPixmap       px(w, h);
  px.fill(Qt::transparent);

  QPainter        p(&px);
  const glm::vec3 roles[7] = {
      rec.biome.colors.base,
      rec.biome.colors.dry,
      rec.biome.colors.subsoil,
      rec.biome.colors.sediment,
      rec.biome.colors.cliff,
      rec.biome.colors.ridge,
      rec.biome.colors.cover,
  };

  for (int k = 0; k < 7; ++k)
    p.fillRect(k * 6, 0, 6, h, glm_to_qcolor(roles[k]));

  p.setPen(QColor(20, 20, 24));
  p.drawRect(0, 0, w - 1, h - 1);
  p.end();

  return QIcon(px);
}

std::string join_tags(const std::vector<std::string> &tags)
{
  std::string out;
  for (size_t i = 0; i < tags.size(); ++i)
  {
    if (i > 0)
      out += ", ";
    out += tags[i];
  }
  return out;
}

std::vector<std::string> split_tags(const std::string &text)
{
  std::vector<std::string> out;
  std::stringstream        ss(text);
  std::string              part;

  while (std::getline(ss, part, ','))
  {
    const size_t first = part.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
      continue;
    const size_t last = part.find_last_not_of(" \t\r\n");
    out.push_back(part.substr(first, last - first + 1));
  }

  return out;
}

} // namespace

// =====================================
// DraggableBiomeListWidget
// =====================================

DraggableBiomeListWidget::DraggableBiomeListWidget(QWidget *parent) : QListWidget(parent)
{
  this->setDragEnabled(true);
  this->setDragDropMode(QAbstractItemView::DragOnly);
  this->setIconSize(QSize(42, 14));
}

void DraggableBiomeListWidget::startDrag(Qt::DropActions)
{
  QListWidgetItem *item = this->currentItem();
  if (!item)
    return;

  const QString biome_id = item->data(Qt::UserRole).toString();
  if (biome_id.isEmpty())
    return;

  auto *mime = new QMimeData;
  mime->setData(BIOME_MIME_TYPE, biome_id.toUtf8());

  auto *drag = new QDrag(this);
  drag->setMimeData(mime);

  QPixmap badge(140, 24);
  badge.fill(QColor(35, 37, 44, 235));
  QPainter p(&badge);
  p.setPen(QColor(240, 240, 245));
  p.drawRect(0, 0, badge.width() - 1, badge.height() - 1);
  p.drawText(badge.rect().adjusted(6, 0, -6, 0),
             Qt::AlignVCenter | Qt::AlignLeft,
             item->text());
  p.end();

  drag->setPixmap(badge);
  drag->setHotSpot(QPoint(12, 12));
  drag->exec(Qt::CopyAction);
}

// =====================================
// BiomeLibraryWidget
// =====================================

BiomeLibraryWidget::BiomeLibraryWidget(QWidget *parent) : QDialog(parent)
{
  this->setWindowTitle("Biome Library");
  this->resize(760, 560);

  this->setup_layout();
  this->refresh_all();

  this->library_listener_token = BiomeLibraryManager::get_instance().add_change_listener(
      [this]()
      {
        if (!this->syncing_ui)
          this->refresh_all();
      });
}

BiomeLibraryWidget::~BiomeLibraryWidget()
{
  if (this->library_listener_token != 0)
    BiomeLibraryManager::get_instance().remove_change_listener(
        this->library_listener_token);
}

void BiomeLibraryWidget::closeEvent(QCloseEvent *event)
{
  this->hide();
  event->ignore();
}

void BiomeLibraryWidget::showEvent(QShowEvent *event)
{
  QDialog::showEvent(event);
  this->refresh_all();
}

void BiomeLibraryWidget::setup_layout()
{
  auto *root = new QVBoxLayout(this);
  root->setContentsMargins(8, 8, 8, 8);
  root->setSpacing(6);

  auto *hint = new QLabel(
      "Drag any biome directly onto a BiomeMap node's 2D LUT canvas to assign it.",
      this);
  hint->setStyleSheet("color: #949495; font-size: 11px;");
  root->addWidget(hint);

  this->tabs = new QTabWidget(this);

  auto *biomes_tab = new QWidget(this);
  this->setup_biomes_tab(biomes_tab);
  this->tabs->addTab(biomes_tab, "Biomes");

  auto *luts_tab = new QWidget(this);
  this->setup_luts_tab(luts_tab);
  this->tabs->addTab(luts_tab, "LUT Templates");

  root->addWidget(this->tabs, 1);
}

void BiomeLibraryWidget::setup_biomes_tab(QWidget *tab)
{
  auto *layout = new QHBoxLayout(tab);
  layout->setContentsMargins(4, 6, 4, 4);

  auto *splitter = new QSplitter(Qt::Horizontal, tab);
  layout->addWidget(splitter);

  // --- Left pane: filterable draggable list

  auto *left = new QWidget(splitter);
  auto *left_layout = new QVBoxLayout(left);
  left_layout->setContentsMargins(0, 0, 4, 0);
  left_layout->setSpacing(6);

  auto *filter_row = new QHBoxLayout;
  filter_row->setSpacing(4);
  this->search_edit = new QLineEdit(left);
  this->search_edit->setPlaceholderText("Search biomes...");
  this->tag_filter_combo = new QComboBox(left);
  this->tag_filter_combo->setMinimumWidth(95);
  filter_row->addWidget(this->search_edit, 1);
  filter_row->addWidget(this->tag_filter_combo);
  left_layout->addLayout(filter_row);

  this->biome_list = new DraggableBiomeListWidget(left);
  left_layout->addWidget(this->biome_list, 1);

  auto *crud_row = new QHBoxLayout;
  crud_row->setSpacing(4);
  this->new_biome_btn = new QPushButton("New", left);
  this->dup_biome_btn = new QPushButton("Duplicate", left);
  this->del_biome_btn = new QPushButton("Delete", left);
  crud_row->addWidget(this->new_biome_btn);
  crud_row->addWidget(this->dup_biome_btn);
  crud_row->addWidget(this->del_biome_btn);
  left_layout->addLayout(crud_row);

  auto *io_row = new QHBoxLayout;
  io_row->setSpacing(4);
  this->import_pack_btn = new QPushButton("Import Pack...", left);
  this->export_pack_btn = new QPushButton("Export User Pack...", left);
  io_row->addWidget(this->import_pack_btn);
  io_row->addWidget(this->export_pack_btn);
  left_layout->addLayout(io_row);

  // --- Right pane: scrollable biome editor

  auto *scroll = new QScrollArea(splitter);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);

  this->editor_container = new QWidget(scroll);
  auto *ed_layout = new QVBoxLayout(this->editor_container);
  ed_layout->setContentsMargins(8, 2, 8, 8);
  ed_layout->setSpacing(8);

  this->readonly_banner = new QLabel(
      "Bundled biome (read-only) — click Duplicate to create an editable user copy.",
      this->editor_container);
  this->readonly_banner->setWordWrap(true);
  this->readonly_banner->setStyleSheet(
      "background-color: #363942; color: #D8DEE9; padding: 6px; border-radius: 4px;");
  ed_layout->addWidget(this->readonly_banner);

  this->swatch_preview = new BiomeSwatchPreview(this->editor_container);
  ed_layout->addWidget(this->swatch_preview);

  auto *meta_form = new QFormLayout;
  meta_form->setSpacing(6);

  this->name_edit = new QLineEdit(this->editor_container);
  this->tags_edit = new QLineEdit(this->editor_container);
  this->tags_edit->setPlaceholderText("e.g. alpine, forest, custom");
  this->display_color_swatch = new ColorSwatch(72, this->editor_container);

  meta_form->addRow("Name:", this->name_edit);
  meta_form->addRow("Tags:", this->tags_edit);
  meta_form->addRow("ID Color:", this->display_color_swatch);
  ed_layout->addLayout(meta_form);

  // 7 surface role colors
  auto *colors_header = new QLabel("Surface Role Colors", this->editor_container);
  QFont bold_f = colors_header->font();
  bold_f.setBold(true);
  colors_header->setFont(bold_f);
  ed_layout->addWidget(colors_header);

  auto *color_grid = new QGridLayout;
  color_grid->setHorizontalSpacing(10);
  color_grid->setVerticalSpacing(5);

  for (int r = 0; r < 7; ++r)
  {
    const int row = r / 2;
    const int col = (r % 2) * 2;
    auto     *lbl = new QLabel(ROLE_LABELS[r], this->editor_container);
    auto     *swatch = new ColorSwatch(72, this->editor_container);
    this->role_swatches[r] = swatch;

    color_grid->addWidget(lbl, row, col);
    color_grid->addWidget(swatch, row, col + 1);

    this->connect(swatch,
                  &QAbstractButton::clicked,
                  this,
                  [this, r]()
                  {
                    if (this->active_record.is_bundled || this->active_biome_id.empty())
                      return;

                    glm::vec3   &target = role_color_ref(this->active_record.biome.colors,
                                                       r);
                    const QColor init = glm_to_qcolor(target);
                    const QColor picked = ColorPickerDialog::get_color(
                        init,
                        this,
                        QString("Select %1 Color").arg(ROLE_LABELS[r]),
                        false);
                    if (!picked.isValid() || picked == init)
                      return;

                    target = qcolor_to_glm(picked);
                    this->role_swatches[r]->set_color(picked);
                    this->swatch_preview->set_biome(this->active_record.biome,
                                                    this->active_record.surface);
                    this->commit_current_biome_edit();
                  });
  }
  ed_layout->addLayout(color_grid);

  // surface style section (Palette / Gradient / PNG Texture)
  auto *style_row = new QHBoxLayout;
  auto *style_lbl = new QLabel("Surface Mode:", this->editor_container);
  style_lbl->setFont(bold_f);
  this->surface_mode_combo = new QComboBox(this->editor_container);
  this->surface_mode_combo->addItem("Terrain Palette",
                                    static_cast<int>(BiomeSurfaceMode::PALETTE));
  this->surface_mode_combo->addItem("Color Gradient",
                                    static_cast<int>(BiomeSurfaceMode::GRADIENT));
  this->surface_mode_combo->addItem("PNG Texture",
                                    static_cast<int>(BiomeSurfaceMode::TEXTURE));
  style_row->addWidget(style_lbl);
  style_row->addWidget(this->surface_mode_combo, 1);
  ed_layout->addLayout(style_row);

  this->gradient_panel = new QWidget(this->editor_container);
  auto *grad_row = new QHBoxLayout(this->gradient_panel);
  grad_row->setContentsMargins(0, 0, 0, 0);
  this->gradient_preset_combo = new QComboBox(this->gradient_panel);
  this->gradient_preset_combo->addItem("(Default Biome Gradient)");
  for (const auto &p : ColorGradientManager::get_instance().get_as_attr_presets())
    this->gradient_preset_combo->addItem(QString::fromStdString(p.name));
  grad_row->addWidget(new QLabel("Preset:", this->gradient_panel));
  grad_row->addWidget(this->gradient_preset_combo, 1);
  ed_layout->addWidget(this->gradient_panel);

  this->texture_panel = new QWidget(this->editor_container);
  auto *tex_vbox = new QVBoxLayout(this->texture_panel);
  tex_vbox->setContentsMargins(0, 0, 0, 0);
  tex_vbox->setSpacing(4);
  auto *tex_file_row = new QHBoxLayout;
  this->texture_path_edit = new QLineEdit(this->texture_panel);
  this->texture_path_edit->setPlaceholderText("Path to PNG/JPG texture...");
  this->texture_browse_btn = new QPushButton("Browse...", this->texture_panel);
  tex_file_row->addWidget(this->texture_path_edit, 1);
  tex_file_row->addWidget(this->texture_browse_btn);
  tex_vbox->addLayout(tex_file_row);

  auto *tex_scale_row = new QHBoxLayout;
  this->texture_scale_spin = new QDoubleSpinBox(this->texture_panel);
  this->texture_scale_spin->setRange(0.1, 64.0);
  this->texture_scale_spin->setSingleStep(0.5);
  this->texture_scale_spin->setValue(4.0);
  tex_scale_row->addWidget(new QLabel("UV Scale:", this->texture_panel));
  tex_scale_row->addWidget(this->texture_scale_spin);
  tex_scale_row->addStretch();
  tex_vbox->addLayout(tex_scale_row);
  ed_layout->addWidget(this->texture_panel);

  this->connect(this->surface_mode_combo,
                &QComboBox::currentIndexChanged,
                this,
                [this](int idx)
                {
                  if (this->syncing_ui || this->active_record.is_bundled ||
                      this->active_biome_id.empty())
                    return;
                  this->active_record.surface.mode = static_cast<BiomeSurfaceMode>(
                      this->surface_mode_combo->itemData(idx).toInt());
                  this->gradient_panel->setVisible(this->active_record.surface.mode ==
                                                   BiomeSurfaceMode::GRADIENT);
                  this->texture_panel->setVisible(this->active_record.surface.mode ==
                                                  BiomeSurfaceMode::TEXTURE);
                  this->swatch_preview->set_biome(this->active_record.biome,
                                                  this->active_record.surface);
                  this->commit_current_biome_edit();
                });

  this->connect(
      this->gradient_preset_combo,
      &QComboBox::currentIndexChanged,
      this,
      [this](int idx)
      {
        if (this->syncing_ui || this->active_record.is_bundled ||
            this->active_biome_id.empty())
          return;
        if (idx == 0)
        {
          this->active_record.surface.gradient_preset.clear();
          this->active_record.surface.gradient_stops.clear();
        }
        else
        {
          const std::string name = this->gradient_preset_combo->itemText(idx)
                                       .toStdString();
          this->active_record.surface.gradient_preset = name;
          for (const auto &p : ColorGradientManager::get_instance().get_as_attr_presets())
          {
            if (p.name != name)
              continue;
            this->active_record.surface.gradient_stops.clear();
            for (const auto &s : p.stops)
              this->active_record.surface.gradient_stops.push_back(
                  BiomeGradientStop{s.position, {s.color[0], s.color[1], s.color[2]}});
            break;
          }
        }
        this->swatch_preview->set_biome(this->active_record.biome,
                                        this->active_record.surface);
        this->commit_current_biome_edit();
      });

  this->connect(this->texture_browse_btn,
                &QPushButton::clicked,
                this,
                [this]()
                {
                  if (this->active_record.is_bundled || this->active_biome_id.empty())
                    return;
                  QString fname = QFileDialog::getOpenFileName(
                      this,
                      "Select Biome Texture",
                      "",
                      "Images (*.png *.jpg *.jpeg *.tif *.tiff *.bmp)");
                  if (fname.isEmpty())
                    return;
                  this->texture_path_edit->setText(fname);
                  this->active_record.surface.image_path = fname.toStdString();
                  this->swatch_preview->set_biome(this->active_record.biome,
                                                  this->active_record.surface);
                  this->commit_current_biome_edit();
                });

  this->connect(this->texture_scale_spin,
                QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                this,
                [this](double val)
                {
                  if (this->syncing_ui || this->active_record.is_bundled ||
                      this->active_biome_id.empty())
                    return;
                  this->active_record.surface.uv_scale = static_cast<float>(val);
                  this->swatch_preview->set_biome(this->active_record.biome,
                                                  this->active_record.surface);
                  this->commit_current_biome_edit();
                });

  // scalars section
  auto *scalar_hdr = new QHBoxLayout;
  auto *scalar_lbl = new QLabel("Biome Scalars", this->editor_container);
  scalar_lbl->setFont(bold_f);
  this->add_scalar_btn = new QPushButton("+ Add Scalar", this->editor_container);
  scalar_hdr->addWidget(scalar_lbl);
  scalar_hdr->addStretch();
  scalar_hdr->addWidget(this->add_scalar_btn);
  ed_layout->addLayout(scalar_hdr);

  this->scalars_table = new QTableWidget(0, 3, this->editor_container);
  this->scalars_table->setHorizontalHeaderLabels({"Key", "Value", ""});
  this->scalars_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  this->scalars_table->horizontalHeader()->setSectionResizeMode(
      1,
      QHeaderView::ResizeToContents);
  this->scalars_table->horizontalHeader()->setSectionResizeMode(
      2,
      QHeaderView::ResizeToContents);
  this->scalars_table->verticalHeader()->setVisible(false);
  this->scalars_table->setMinimumHeight(120);
  ed_layout->addWidget(this->scalars_table);

  ed_layout->addStretch();
  scroll->setWidget(this->editor_container);

  splitter->setStretchFactor(0, 2);
  splitter->setStretchFactor(1, 3);

  // --- Connections

  this->connect(this->search_edit,
                &QLineEdit::textChanged,
                this,
                [this](const QString &) { this->refresh_biome_list(); });

  this->connect(this->tag_filter_combo,
                QOverload<int>::of(&QComboBox::currentIndexChanged),
                this,
                [this](int)
                {
                  if (!this->syncing_ui)
                    this->refresh_biome_list();
                });

  this->connect(this->biome_list,
                &QListWidget::currentItemChanged,
                this,
                [this](QListWidgetItem *curr, QListWidgetItem *)
                {
                  if (this->syncing_ui || !curr)
                    return;
                  this->load_biome_into_editor(
                      curr->data(Qt::UserRole).toString().toStdString());
                });

  this->connect(
      this->new_biome_btn,
      &QPushButton::clicked,
      this,
      [this]()
      {
        BiomeRecord rec;
        rec.biome = hmap::Biome("New Biome");
        rec.tags = {"custom"};
        for (const auto &s : BiomeLibraryManager::get_instance().get_scalars())
          rec.biome.scalars[s.key] = s.default_val;

        const std::string id = BiomeLibraryManager::get_instance().upsert_user_biome(
            std::move(rec));
        this->active_biome_id = id;
        this->refresh_all();
        this->load_biome_into_editor(id);
      });

  this->connect(
      this->dup_biome_btn,
      &QPushButton::clicked,
      this,
      [this]()
      {
        if (this->active_biome_id.empty())
          return;

        const std::string new_id = BiomeLibraryManager::get_instance().duplicate_biome(
            this->active_biome_id);
        if (!new_id.empty())
        {
          this->active_biome_id = new_id;
          this->refresh_all();
          this->load_biome_into_editor(new_id);
        }
      });

  this->connect(this->del_biome_btn,
                &QPushButton::clicked,
                this,
                [this]()
                {
                  if (this->active_biome_id.empty() || this->active_record.is_bundled)
                    return;

                  BiomeLibraryManager::get_instance().delete_user_biome(
                      this->active_biome_id);
                  this->active_biome_id.clear();
                  this->refresh_all();
                });

  this->connect(this->import_pack_btn,
                &QPushButton::clicked,
                this,
                [this]()
                {
                  const QString fname = QFileDialog::getOpenFileName(
                      this,
                      "Import Biome Pack",
                      QString(),
                      "Biome Pack JSON (*.json)");
                  if (!fname.isEmpty())
                    BiomeLibraryManager::get_instance().import_pack(fname.toStdString());
                });

  this->connect(
      this->export_pack_btn,
      &QPushButton::clicked,
      this,
      [this]()
      {
        const QString fname = QFileDialog::getSaveFileName(this,
                                                           "Export User Biome Pack",
                                                           "my_biomes.json",
                                                           "Biome Pack JSON (*.json)");
        if (!fname.isEmpty())
          BiomeLibraryManager::get_instance().export_user_pack(fname.toStdString());
      });

  this->connect(
      this->name_edit,
      &QLineEdit::editingFinished,
      this,
      [this]()
      {
        if (this->syncing_ui || this->active_record.is_bundled)
          return;
        this->active_record.biome.label = this->name_edit->text().trimmed().toStdString();
        this->commit_current_biome_edit();
      });

  this->connect(this->tags_edit,
                &QLineEdit::editingFinished,
                this,
                [this]()
                {
                  if (this->syncing_ui || this->active_record.is_bundled)
                    return;
                  this->active_record.tags = split_tags(
                      this->tags_edit->text().toStdString());
                  this->commit_current_biome_edit();
                });

  this->connect(
      this->display_color_swatch,
      &QAbstractButton::clicked,
      this,
      [this]()
      {
        if (this->active_record.is_bundled || this->active_biome_id.empty())
          return;

        const QColor init = glm_to_qcolor(get_biome_display_color(this->active_record));
        const QColor picked = ColorPickerDialog::get_color(init,
                                                           this,
                                                           "Select Biome ID Color",
                                                           false);
        if (!picked.isValid() || picked == init)
          return;

        this->active_record.display_color = qcolor_to_glm(picked);
        this->display_color_swatch->set_color(picked);
        this->commit_current_biome_edit();
      });

  this->connect(this->add_scalar_btn,
                &QPushButton::clicked,
                this,
                [this]()
                {
                  if (this->active_record.is_bundled || this->active_biome_id.empty())
                    return;

                  bool          ok = false;
                  const QString key = QInputDialog::getText(this,
                                                            "Add Scalar Parameter",
                                                            "Scalar key (snake_case):",
                                                            QLineEdit::Normal,
                                                            "custom_scalar",
                                                            &ok);
                  if (!ok || key.trimmed().isEmpty())
                    return;

                  const std::string skey = key.trimmed().toStdString();
                  if (this->active_record.biome.scalars.find(skey) ==
                      this->active_record.biome.scalars.end())
                  {
                    BiomeScalarDef def;
                    def.key = skey;
                    def.label = skey;
                    BiomeLibraryManager::get_instance().register_scalar(def);

                    this->active_record.biome.scalars[skey] = 0.5f;
                    this->commit_current_biome_edit();
                    this->load_biome_into_editor(this->active_biome_id);
                  }
                });
}

void BiomeLibraryWidget::setup_luts_tab(QWidget *tab)
{
  auto *layout = new QHBoxLayout(tab);
  layout->setContentsMargins(4, 6, 4, 4);

  auto *splitter = new QSplitter(Qt::Horizontal, tab);
  layout->addWidget(splitter);

  auto *left = new QWidget(splitter);
  auto *left_layout = new QVBoxLayout(left);
  left_layout->setContentsMargins(0, 0, 4, 0);

  this->lut_list = new QListWidget(left);
  this->del_lut_btn = new QPushButton("Delete User Template", left);
  left_layout->addWidget(this->lut_list, 1);
  left_layout->addWidget(this->del_lut_btn);

  auto *right = new QWidget(splitter);
  auto *right_layout = new QVBoxLayout(right);
  right_layout->setContentsMargins(8, 4, 8, 4);

  this->lut_preview_canvas = new BiomeLutCanvas(right);
  this->lut_preview_canvas->setEnabled(false); // read-only template preview
  this->lut_info_label = new QLabel("", right);
  this->lut_info_label->setWordWrap(true);
  this->lut_info_label->setStyleSheet("color: #949495;");

  right_layout->addWidget(this->lut_preview_canvas);
  right_layout->addWidget(this->lut_info_label);
  right_layout->addStretch();

  splitter->setStretchFactor(0, 2);
  splitter->setStretchFactor(1, 3);

  this->connect(this->lut_list,
                &QListWidget::currentItemChanged,
                this,
                [this](QListWidgetItem *curr, QListWidgetItem *)
                {
                  if (this->syncing_ui || !curr)
                    return;
                  this->load_lut_preview(
                      curr->data(Qt::UserRole).toString().toStdString());
                });

  this->connect(this->del_lut_btn,
                &QPushButton::clicked,
                this,
                [this]()
                {
                  if (this->active_lut_id.empty())
                    return;
                  BiomeLibraryManager::get_instance().delete_user_lut_preset(
                      this->active_lut_id);
                  this->active_lut_id.clear();
                  this->refresh_lut_list();
                });
}

// --- Data refresh & editing

void BiomeLibraryWidget::refresh_all()
{
  this->refresh_tag_filter();
  this->refresh_biome_list();
  this->refresh_lut_list();
}

void BiomeLibraryWidget::refresh_tag_filter()
{
  this->syncing_ui = true;
  const QString prev = this->tag_filter_combo->currentText();

  std::set<std::string> all_tags;
  for (const auto &b : BiomeLibraryManager::get_instance().get_biomes())
    for (const auto &t : b.tags)
      all_tags.insert(t);

  this->tag_filter_combo->clear();
  this->tag_filter_combo->addItem("All Tags");
  for (const auto &t : all_tags)
    this->tag_filter_combo->addItem(QString::fromStdString(t));

  const int idx = this->tag_filter_combo->findText(prev);
  this->tag_filter_combo->setCurrentIndex(idx >= 0 ? idx : 0);
  this->syncing_ui = false;
}

void BiomeLibraryWidget::refresh_biome_list()
{
  this->syncing_ui = true;

  const QString     query = this->search_edit->text().trimmed().toLower();
  const std::string tag_filter = this->tag_filter_combo->currentIndex() > 0
                                     ? this->tag_filter_combo->currentText().toStdString()
                                     : std::string{};

  this->biome_list->clear();
  int select_row = -1;

  for (const auto &rec : BiomeLibraryManager::get_instance().get_biomes())
  {
    const QString label = QString::fromStdString(rec.biome.label);

    if (!query.isEmpty() && !label.toLower().contains(query))
      continue;

    if (!tag_filter.empty() &&
        std::find(rec.tags.begin(), rec.tags.end(), tag_filter) == rec.tags.end())
      continue;

    const QString display = label + (rec.is_bundled ? "" : "  [User]");
    auto         *item = new QListWidgetItem(make_biome_strip_icon(rec), display);
    item->setData(Qt::UserRole, QString::fromStdString(rec.id));
    this->biome_list->addItem(item);

    if (rec.id == this->active_biome_id)
      select_row = this->biome_list->count() - 1;
  }

  if (select_row < 0 && this->biome_list->count() > 0)
    select_row = 0;

  if (select_row >= 0)
  {
    this->biome_list->setCurrentRow(select_row);
    const std::string id = this->biome_list->item(select_row)
                               ->data(Qt::UserRole)
                               .toString()
                               .toStdString();
    this->syncing_ui = false;
    this->load_biome_into_editor(id);
  }
  else
  {
    this->active_biome_id.clear();
    this->editor_container->setEnabled(false);
    this->syncing_ui = false;
  }
}

void BiomeLibraryWidget::load_biome_into_editor(const std::string &biome_id)
{
  const BiomeRecord *rec = BiomeLibraryManager::get_instance().find_biome(biome_id);
  if (!rec)
  {
    this->editor_container->setEnabled(false);
    return;
  }

  this->syncing_ui = true;
  this->active_biome_id = biome_id;
  this->active_record = *rec;
  this->editor_container->setEnabled(true);

  const bool editable = !rec->is_bundled;
  this->readonly_banner->setVisible(!editable);
  this->del_biome_btn->setEnabled(editable);
  this->name_edit->setReadOnly(!editable);
  this->tags_edit->setReadOnly(!editable);
  this->display_color_swatch->setEnabled(editable);
  this->add_scalar_btn->setEnabled(editable);

  this->swatch_preview->set_biome(rec->biome, rec->surface);
  this->name_edit->setText(QString::fromStdString(rec->biome.label));
  this->tags_edit->setText(QString::fromStdString(join_tags(rec->tags)));
  this->display_color_swatch->set_color(glm_to_qcolor(get_biome_display_color(*rec)));

  this->surface_mode_combo->setCurrentIndex(static_cast<int>(rec->surface.mode));
  this->surface_mode_combo->setEnabled(editable);
  this->gradient_panel->setVisible(rec->surface.mode == BiomeSurfaceMode::GRADIENT);
  this->gradient_preset_combo->setEnabled(editable);
  int preset_idx = this->gradient_preset_combo->findText(
      QString::fromStdString(rec->surface.gradient_preset));
  this->gradient_preset_combo->setCurrentIndex(preset_idx >= 0 ? preset_idx : 0);
  this->texture_panel->setVisible(rec->surface.mode == BiomeSurfaceMode::TEXTURE);
  this->texture_path_edit->setText(QString::fromStdString(rec->surface.image_path));
  this->texture_path_edit->setReadOnly(!editable);
  this->texture_browse_btn->setEnabled(editable);
  this->texture_scale_spin->setValue(rec->surface.uv_scale);
  this->texture_scale_spin->setEnabled(editable);

  hmap::BiomeColors colors = rec->biome.colors;
  for (int r = 0; r < 7; ++r)
  {
    this->role_swatches[r]->set_color(glm_to_qcolor(role_color_ref(colors, r)));
    this->role_swatches[r]->setEnabled(editable);
  }

  // populate scalars table (sorted by key)
  std::vector<std::string> keys;
  keys.reserve(rec->biome.scalars.size());
  for (const auto &[k, _] : rec->biome.scalars)
    keys.push_back(k);
  std::sort(keys.begin(), keys.end());

  this->scalars_table->setRowCount(static_cast<int>(keys.size()));
  for (int row = 0; row < static_cast<int>(keys.size()); ++row)
  {
    const std::string &key = keys[row];
    const float        val = rec->biome.scalars.at(key);

    auto *key_item = new QTableWidgetItem(QString::fromStdString(key));
    key_item->setFlags(key_item->flags() & ~Qt::ItemIsEditable);
    this->scalars_table->setItem(row, 0, key_item);

    auto *spin = new QDoubleSpinBox(this->scalars_table);
    spin->setDecimals(3);
    spin->setSingleStep(0.05);
    if (const auto *def = BiomeLibraryManager::get_instance().find_scalar(key))
      spin->setRange(def->min_val, def->max_val);
    else
      spin->setRange(-100.0, 100.0);
    spin->setValue(val);
    spin->setEnabled(editable);
    this->scalars_table->setCellWidget(row, 1, spin);

    this->connect(spin,
                  QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                  this,
                  [this, key](double v)
                  {
                    if (this->syncing_ui || this->active_record.is_bundled)
                      return;
                    this->active_record.biome.scalars[key] = static_cast<float>(v);
                    this->commit_current_biome_edit();
                  });

    auto *rm_btn = new QPushButton("×", this->scalars_table);
    rm_btn->setFixedWidth(26);
    rm_btn->setEnabled(editable);
    this->scalars_table->setCellWidget(row, 2, rm_btn);

    this->connect(rm_btn,
                  &QPushButton::clicked,
                  this,
                  [this, key]()
                  {
                    if (this->active_record.is_bundled)
                      return;
                    this->active_record.biome.scalars.erase(key);
                    this->commit_current_biome_edit();
                    this->load_biome_into_editor(this->active_biome_id);
                  });
  }

  this->syncing_ui = false;
}

void BiomeLibraryWidget::commit_current_biome_edit()
{
  if (this->active_record.is_bundled || this->active_biome_id.empty())
    return;

  this->syncing_ui = true;
  this->active_biome_id = BiomeLibraryManager::get_instance().upsert_user_biome(
      this->active_record);
  this->syncing_ui = false;

  // update matching list item icon/label without losing focus
  for (int row = 0; row < this->biome_list->count(); ++row)
  {
    QListWidgetItem *item = this->biome_list->item(row);
    if (item &&
        item->data(Qt::UserRole).toString().toStdString() == this->active_biome_id)
    {
      item->setText(QString::fromStdString(this->active_record.biome.label) + "  [User]");
      item->setIcon(make_biome_strip_icon(this->active_record));
      break;
    }
  }
}

void BiomeLibraryWidget::refresh_lut_list()
{
  this->syncing_ui = true;
  this->lut_list->clear();

  int select_row = -1;
  for (const auto &tpl : BiomeLibraryManager::get_instance().get_lut_presets())
  {
    const QString text = QString::fromStdString(tpl.name) +
                         (tpl.is_bundled ? "" : "  [User]");
    auto *item = new QListWidgetItem(text);
    item->setData(Qt::UserRole, QString::fromStdString(tpl.id));
    this->lut_list->addItem(item);

    if (tpl.id == this->active_lut_id)
      select_row = this->lut_list->count() - 1;
  }

  if (select_row < 0 && this->lut_list->count() > 0)
    select_row = 0;

  if (select_row >= 0)
  {
    this->lut_list->setCurrentRow(select_row);
    const std::string id = this->lut_list->item(select_row)
                               ->data(Qt::UserRole)
                               .toString()
                               .toStdString();
    this->syncing_ui = false;
    this->load_lut_preview(id);
  }
  else
  {
    this->active_lut_id.clear();
    this->del_lut_btn->setEnabled(false);
    this->syncing_ui = false;
  }
}

void BiomeLibraryWidget::load_lut_preview(const std::string &lut_id)
{
  const BiomeLutData *tpl = BiomeLibraryManager::get_instance().find_lut_preset(lut_id);
  if (!tpl)
  {
    this->del_lut_btn->setEnabled(false);
    return;
  }

  this->active_lut_id = lut_id;
  this->del_lut_btn->setEnabled(!tpl->is_bundled);
  this->lut_preview_canvas->set_lut_data(*tpl);

  this->lut_info_label->setText(
      QString("%1 — %2 biomes (%3 × %4). Apply from any BiomeMap node's template menu.")
          .arg(QString::fromStdString(tpl->name))
          .arg(tpl->entries.size())
          .arg(QString::fromStdString(tpl->x_label))
          .arg(QString::fromStdString(tpl->y_label)));
}

} // namespace hesiod

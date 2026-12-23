/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidgetAction>

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/biomes/biome_lut_canvas.hpp"
#include "hesiod/gui/widgets/biomes/biome_lut_editor_widget.hpp"
#include "hesiod/gui/widgets/controls/color_swatch.hpp"
#include "hesiod/gui/widgets/dialogs/color_picker_dialog.hpp"
#include "hesiod/gui/widgets/shell/menu_chrome.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/biomes/biome_library_manager.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

namespace
{

constexpr const char *A_LUT_JSON = "lut_json";
constexpr const char *A_TEMPERATURE = "temperature";
constexpr const char *A_NORMALIZE_INPUTS = "normalize_inputs";
constexpr const char *A_PREVIEW_MODE = "preview_mode";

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

} // namespace

// --- Static predicates

bool BiomeLutEditorWidget::is_needed(const BaseNode &node)
{
  return node.get_meta_group().current().find(A_LUT_JSON) != nullptr;
}

bool BiomeLutEditorWidget::is_hidden_attribute(const std::string &key)
{
  return key == A_LUT_JSON;
}

// --- Construction & lifetime

BiomeLutEditorWidget::BiomeLutEditorWidget(NodeResolver resolver_, QWidget *parent)
    : QWidget(parent), resolver(std::move(resolver_))
{
  this->setup_layout();
  this->populate_template_combo();
  this->sync_from_model();

  this->library_listener_token = BiomeLibraryManager::get_instance().add_change_listener(
      [this]()
      {
        this->populate_template_combo();
        this->refresh_selected_entry_ui();
      });
}

BiomeLutEditorWidget::~BiomeLutEditorWidget()
{
  if (this->library_listener_token != 0)
    BiomeLibraryManager::get_instance().remove_change_listener(
        this->library_listener_token);
}

// --- Layout

void BiomeLutEditorWidget::setup_layout()
{
  auto *root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 4);
  root->setSpacing(6);

  // --- Top bar: LUT templates + Biome Library launcher

  auto *top_row = new QHBoxLayout;
  top_row->setContentsMargins(0, 0, 0, 0);
  top_row->setSpacing(4);

  this->template_combo = new QComboBox(this);
  this->template_combo->setToolTip("Apply a 2D Biome LUT template from the library");
  this->template_combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

  this->save_template_btn = new QPushButton("Save LUT", this);
  this->save_template_btn->setToolTip(
      "Save current 2D LUT layout as a reusable template");

  this->open_library_btn = new QPushButton("Library...", this);
  this->open_library_btn->setIcon(HSD_ICON("palette"));
  this->open_library_btn->setToolTip("Open the global Biome Library window");

  top_row->addWidget(this->template_combo, 1);
  top_row->addWidget(this->save_template_btn);
  top_row->addWidget(this->open_library_btn);
  root->addLayout(top_row);

  // --- Canvas view strip

  auto *view_row = new QHBoxLayout;
  view_row->setContentsMargins(0, 0, 0, 0);
  view_row->setSpacing(6);

  this->base_color_check = new QCheckBox("Surface Colors", this);
  this->base_color_check->setToolTip(
      "Show biome base surface colors instead of ID colors");

  this->density_overlay_check = new QCheckBox("Terrain Data", this);
  this->density_overlay_check->setChecked(true);
  this->density_overlay_check->setToolTip(
      "Overlay the 2D distribution of connected terrain inputs");

  this->add_biome_btn = new QPushButton("+ Add", this);
  this->add_biome_btn->setToolTip("Add a biome from the library to this LUT");

  view_row->addWidget(this->base_color_check);
  view_row->addWidget(this->density_overlay_check);
  view_row->addStretch();
  view_row->addWidget(this->add_biome_btn);
  root->addLayout(view_row);

  // --- Interactive 2D Whittaker canvas

  this->canvas = new BiomeLutCanvas(this);
  root->addWidget(this->canvas);

  // --- Selected entry details panel

  this->entry_panel = new QFrame(this);
  this->entry_panel->setFrameShape(QFrame::StyledPanel);

  auto *entry_layout = new QVBoxLayout(this->entry_panel);
  entry_layout->setContentsMargins(6, 6, 6, 6);
  entry_layout->setSpacing(5);

  // title + status row
  auto *header_row = new QHBoxLayout;
  header_row->setSpacing(6);
  this->entry_title_label = new QLabel("Select a biome pin", this->entry_panel);
  QFont bold_font = this->entry_title_label->font();
  bold_font.setBold(true);
  this->entry_title_label->setFont(bold_font);

  this->entry_status_label = new QLabel("", this->entry_panel);
  this->entry_status_label->setStyleSheet("color: #949495; font-size: 11px;");

  header_row->addWidget(this->entry_title_label);
  header_row->addStretch();
  header_row->addWidget(this->entry_status_label);
  entry_layout->addLayout(header_row);

  // X / Y / Weight spinboxes
  auto *coord_row = new QHBoxLayout;
  coord_row->setSpacing(4);

  auto make_spin = [this](double min_v, double max_v, double step)
  {
    auto *sb = new QDoubleSpinBox(this->entry_panel);
    sb->setRange(min_v, max_v);
    sb->setSingleStep(step);
    sb->setDecimals(2);
    sb->setFixedWidth(58);
    return sb;
  };

  this->x_spin = make_spin(0.0, 1.0, 0.02);
  this->y_spin = make_spin(0.0, 1.0, 0.02);
  this->weight_spin = make_spin(0.1, 4.0, 0.1);

  coord_row->addWidget(new QLabel("X:", this->entry_panel));
  coord_row->addWidget(this->x_spin);
  coord_row->addWidget(new QLabel("Y:", this->entry_panel));
  coord_row->addWidget(this->y_spin);
  coord_row->addWidget(new QLabel("W:", this->entry_panel));
  coord_row->addWidget(this->weight_spin);
  coord_row->addStretch();
  entry_layout->addLayout(coord_row);

  // 7 surface role swatches (compact 2-row grid)
  auto *colors_grid = new QGridLayout;
  colors_grid->setContentsMargins(0, 2, 0, 2);
  colors_grid->setHorizontalSpacing(6);
  colors_grid->setVerticalSpacing(3);

  for (int r = 0; r < 7; ++r)
  {
    const int row = r / 4;
    const int col = (r % 4) * 2;

    auto *lbl = new QLabel(ROLE_LABELS[r], this->entry_panel);
    lbl->setStyleSheet("font-size: 10px;");

    auto *swatch = new ColorSwatch(38, this->entry_panel);
    swatch->setToolTip(
        QString("Edit local '%1' color for this LUT entry").arg(ROLE_LABELS[r]));
    this->role_swatches[r] = swatch;

    colors_grid->addWidget(lbl, row, col);
    colors_grid->addWidget(swatch, row, col + 1);

    this->connect(swatch,
                  &QAbstractButton::clicked,
                  this,
                  [this, r]() { this->apply_color_edit(r); });
  }
  entry_layout->addLayout(colors_grid);

  // entry action buttons
  auto *btn_row = new QHBoxLayout;
  btn_row->setSpacing(4);

  this->swap_btn = new QPushButton("Swap...", this->entry_panel);
  this->sync_btn = new QPushButton("Sync", this->entry_panel);
  this->sync_btn->setToolTip("Reload colors and scalars from the Biome Library");
  this->save_to_lib_btn = new QPushButton("Save to Lib", this->entry_panel);
  this->save_to_lib_btn->setToolTip("Save this biome into your persistent user library");
  this->remove_btn = new QPushButton("Remove", this->entry_panel);

  btn_row->addWidget(this->swap_btn);
  btn_row->addWidget(this->sync_btn);
  btn_row->addWidget(this->save_to_lib_btn);
  btn_row->addStretch();
  btn_row->addWidget(this->remove_btn);
  entry_layout->addLayout(btn_row);

  root->addWidget(this->entry_panel);

  // --- Connections

  this->connect(this->open_library_btn,
                &QPushButton::clicked,
                this,
                &BiomeLutEditorWidget::open_library_requested);

  this->connect(this->base_color_check,
                &QCheckBox::toggled,
                this->canvas,
                &BiomeLutCanvas::set_show_base_colors);

  this->connect(this->density_overlay_check,
                &QCheckBox::toggled,
                this->canvas,
                &BiomeLutCanvas::set_show_density_overlay);

  this->connect(this->add_biome_btn,
                &QPushButton::clicked,
                this,
                [this]() { this->prompt_pick_biome_at({0.5f, 0.5f}, -1); });

  this->connect(
      this->template_combo,
      QOverload<int>::of(&QComboBox::activated),
      this,
      [this](int idx)
      {
        if (this->syncing_ui || idx <= 0)
          return;

        const std::string
            lut_id = this->template_combo->itemData(idx).toString().toStdString();
        if (const BiomeLutData *tpl = BiomeLibraryManager::get_instance().find_lut_preset(
                lut_id))
        {
          this->current_lut = *tpl;
          this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ true);
          this->canvas->set_lut_data(this->current_lut);
          this->canvas->set_selected_index(this->current_lut.entries.empty() ? -1 : 0);
          this->refresh_selected_entry_ui();
        }

        this->syncing_ui = true;
        this->template_combo->setCurrentIndex(0);
        this->syncing_ui = false;
      });

  this->connect(this->save_template_btn,
                &QPushButton::clicked,
                this,
                [this]()
                {
                  bool          ok = false;
                  const QString name = QInputDialog::getText(
                      this,
                      "Save LUT Template",
                      "Template name:",
                      QLineEdit::Normal,
                      QString::fromStdString(this->current_lut.name),
                      &ok);
                  if (!ok || name.trimmed().isEmpty())
                    return;

                  BiomeLutData copy = this->current_lut;
                  copy.id.clear();
                  copy.name = name.trimmed().toStdString();
                  BiomeLibraryManager::get_instance().upsert_user_lut_preset(
                      std::move(copy));
                });

  // canvas interactions
  this->connect(this->canvas,
                &BiomeLutCanvas::selection_changed,
                this,
                [this](int) { this->refresh_selected_entry_ui(); });

  this->connect(this->canvas,
                &BiomeLutCanvas::edit_started,
                this,
                &BiomeLutEditorWidget::edit_started);

  this->connect(this->canvas,
                &BiomeLutCanvas::lut_preview_changed,
                this,
                [this](const BiomeLutData &preview)
                {
                  this->current_lut = preview;
                  this->refresh_selected_entry_ui();
                });

  this->connect(this->canvas,
                &BiomeLutCanvas::lut_committed,
                this,
                [this](const BiomeLutData &committed)
                {
                  this->current_lut = committed;
                  this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ false);
                  this->refresh_selected_entry_ui();
                });

  this->connect(this->canvas,
                &BiomeLutCanvas::edit_ended,
                this,
                &BiomeLutEditorWidget::edit_ended);

  this->connect(this->canvas,
                &BiomeLutCanvas::add_biome_requested,
                this,
                [this](const glm::vec2 &pos) { this->prompt_pick_biome_at(pos, -1); });

  this->connect(
      this->canvas,
      &BiomeLutCanvas::biome_dropped,
      this,
      [this](const std::string &biome_id, const glm::vec2 &pos)
      {
        const BiomeRecord *rec = BiomeLibraryManager::get_instance().find_biome(biome_id);
        if (!rec)
          return;

        this->current_lut.entries.push_back(make_lut_entry_from_record(*rec, pos, 1.0f));
        this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ true);
        this->canvas->set_lut_data(this->current_lut);
        this->canvas->set_selected_index(
            static_cast<int>(this->current_lut.entries.size()) - 1);
        this->refresh_selected_entry_ui();
      });

  this->connect(
      this->canvas,
      &BiomeLutCanvas::remove_entry_requested,
      this,
      [this](int idx)
      {
        if (idx < 0 || idx >= static_cast<int>(this->current_lut.entries.size()))
          return;

        this->current_lut.entries.erase(this->current_lut.entries.begin() + idx);
        this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ true);
        this->canvas->set_lut_data(this->current_lut);
        this->refresh_selected_entry_ui();
      });

  this->connect(this->canvas,
                &BiomeLutCanvas::duplicate_entry_requested,
                this,
                [this](int idx)
                {
                  if (idx < 0 ||
                      idx >= static_cast<int>(this->current_lut.entries.size()))
                    return;

                  BiomeLutEntryData copy = this->current_lut.entries[idx];
                  copy.centroid.x = std::clamp(copy.centroid.x + 0.06f, 0.0f, 1.0f);
                  copy.centroid.y = std::clamp(copy.centroid.y + 0.06f, 0.0f, 1.0f);
                  this->current_lut.entries.push_back(std::move(copy));
                  this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ true);
                  this->canvas->set_lut_data(this->current_lut);
                  this->canvas->set_selected_index(
                      static_cast<int>(this->current_lut.entries.size()) - 1);
                  this->refresh_selected_entry_ui();
                });

  // spinbox edits
  auto connect_spin = [this](QDoubleSpinBox *sb, auto setter)
  {
    this->connect(
        sb,
        QOverload<double>::of(&QDoubleSpinBox::valueChanged),
        this,
        [this, setter](double val)
        {
          if (this->syncing_ui)
            return;

          const int idx = this->canvas->selected_index();
          if (idx < 0 || idx >= static_cast<int>(this->current_lut.entries.size()))
            return;

          setter(this->current_lut.entries[idx], static_cast<float>(val));
          this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ true);
          this->canvas->set_lut_data(this->current_lut);
        });
  };

  connect_spin(this->x_spin, [](BiomeLutEntryData &e, float v) { e.centroid.x = v; });
  connect_spin(this->y_spin, [](BiomeLutEntryData &e, float v) { e.centroid.y = v; });
  connect_spin(this->weight_spin, [](BiomeLutEntryData &e, float v) { e.weight = v; });

  // entry action buttons
  this->connect(
      this->swap_btn,
      &QPushButton::clicked,
      this,
      [this]()
      {
        const int idx = this->canvas->selected_index();
        if (idx < 0 || idx >= static_cast<int>(this->current_lut.entries.size()))
          return;

        this->prompt_pick_biome_at(this->current_lut.entries[idx].centroid, idx);
      });

  this->connect(this->sync_btn,
                &QPushButton::clicked,
                this,
                [this]()
                {
                  const int idx = this->canvas->selected_index();
                  if (idx < 0 ||
                      idx >= static_cast<int>(this->current_lut.entries.size()))
                    return;

                  auto              &entry = this->current_lut.entries[idx];
                  const BiomeRecord *rec = BiomeLibraryManager::get_instance().find_biome(
                      entry.source_id);
                  if (!rec)
                    return;

                  entry.biome = rec->biome;
                  entry.display_color = rec->display_color;
                  entry.modified = false;

                  this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ true);
                  this->canvas->set_lut_data(this->current_lut);
                  this->refresh_selected_entry_ui();
                });

  this->connect(
      this->save_to_lib_btn,
      &QPushButton::clicked,
      this,
      [this]()
      {
        const int idx = this->canvas->selected_index();
        if (idx < 0 || idx >= static_cast<int>(this->current_lut.entries.size()))
          return;

        auto         &entry = this->current_lut.entries[idx];
        bool          ok = false;
        const QString name = QInputDialog::getText(
            this,
            "Save Biome to Library",
            "Biome name:",
            QLineEdit::Normal,
            QString::fromStdString(entry.biome.label),
            &ok);
        if (!ok || name.trimmed().isEmpty())
          return;

        BiomeRecord rec;
        rec.biome = entry.biome;
        rec.biome.label = name.trimmed().toStdString();
        rec.display_color = entry.display_color;
        rec.tags = {"custom"};

        // update existing user record if same name & non-bundled
        if (const BiomeRecord *existing = BiomeLibraryManager::get_instance().find_biome(
                entry.source_id);
            existing && !existing->is_bundled && existing->biome.label == rec.biome.label)
        {
          rec.id = existing->id;
          rec.tags = existing->tags;
        }

        const std::string saved_id = BiomeLibraryManager::get_instance()
                                         .upsert_user_biome(std::move(rec));

        entry.biome.label = name.trimmed().toStdString();
        entry.source_id = saved_id;
        entry.modified = false;

        this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ true);
        this->canvas->set_lut_data(this->current_lut);
        this->refresh_selected_entry_ui();
      });

  this->connect(
      this->remove_btn,
      &QPushButton::clicked,
      this,
      [this]()
      {
        const int idx = this->canvas->selected_index();
        if (idx < 0 || idx >= static_cast<int>(this->current_lut.entries.size()))
          return;

        this->current_lut.entries.erase(this->current_lut.entries.begin() + idx);
        this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ true);
        this->canvas->set_lut_data(this->current_lut);
        this->refresh_selected_entry_ui();
      });
}

// --- Sync & Helpers

void BiomeLutEditorWidget::populate_template_combo()
{
  this->syncing_ui = true;
  this->template_combo->clear();
  this->template_combo->addItem("Apply LUT Template...", QString());

  for (const auto &tpl : BiomeLibraryManager::get_instance().get_lut_presets())
  {
    const QString label = QString::fromStdString(tpl.name) +
                          (tpl.is_bundled ? "" : " (User)");
    this->template_combo->addItem(label, QString::fromStdString(tpl.id));
  }

  this->syncing_ui = false;
}

void BiomeLutEditorWidget::sync_from_model()
{
  BaseNode *p_node = this->resolver ? this->resolver() : nullptr;
  if (!p_node)
    return;

  if (p_node->get_meta_group().current().find(A_LUT_JSON))
  {
    const std::string raw = p_node->val<std::string>(A_LUT_JSON);
    this->current_lut = biome_lut_data_from_string(raw);
    this->canvas->set_lut_data(this->current_lut);
  }

  if (p_node->get_meta_group().current().find(A_TEMPERATURE))
    this->canvas->set_temperature(p_node->val<float>(A_TEMPERATURE));

  if (p_node->get_meta_group().current().find(A_PREVIEW_MODE))
  {
    const bool show_base = (p_node->val<int>(A_PREVIEW_MODE) == 1);
    this->syncing_ui = true;
    this->base_color_check->setChecked(show_base);
    this->canvas->set_show_base_colors(show_base);
    this->syncing_ui = false;
  }

  this->refresh_density_overlay();
  this->refresh_selected_entry_ui();
}

void BiomeLutEditorWidget::refresh_density_overlay()
{
  BaseNode *p_node = this->resolver ? this->resolver() : nullptr;
  if (!p_node)
    return;

  const auto *p_x = p_node->get_value_ref<hmap::VirtualArray>("x");
  const auto *p_y = p_node->get_value_ref<hmap::VirtualArray>("y");

  if (!p_x || !p_y)
  {
    this->canvas->set_density_grid({}, 0);
    return;
  }

  constexpr int SAMPLE_RES = 64;
  constexpr int HIST_RES = 40;

  hmap::Array ax = p_x->to_array({SAMPLE_RES, SAMPLE_RES}, p_node->cfg().cm_cpu);
  hmap::Array ay = p_y->to_array({SAMPLE_RES, SAMPLE_RES}, p_node->cfg().cm_cpu);

  const bool normalize = p_node->get_meta_group().current().find(A_NORMALIZE_INPUTS) &&
                         p_node->val<bool>(A_NORMALIZE_INPUTS);

  float xmin = 0.0f;
  float xmax = 1.0f;
  float ymin = 0.0f;
  float ymax = 1.0f;

  if (normalize)
  {
    xmin = ax.min();
    xmax = ax.max();
    ymin = ay.min();
    ymax = ay.max();
  }

  std::vector<float> hist(HIST_RES * HIST_RES, 0.0f);
  float              peak = 0.0f;

  for (int j = 0; j < SAMPLE_RES; ++j)
  {
    for (int i = 0; i < SAMPLE_RES; ++i)
    {
      float vx = ax(i, j);
      float vy = ay(i, j);

      if (normalize)
      {
        if (xmax > xmin)
          vx = (vx - xmin) / (xmax - xmin);
        if (ymax > ymin)
          vy = (vy - ymin) / (ymax - ymin);
      }

      const int bx = std::clamp(static_cast<int>(vx * (HIST_RES - 1) + 0.5f),
                                0,
                                HIST_RES - 1);
      const int by = std::clamp(static_cast<int>(vy * (HIST_RES - 1) + 0.5f),
                                0,
                                HIST_RES - 1);

      float &cell = hist[by * HIST_RES + bx];
      cell += 1.0f;
      peak = std::max(peak, cell);
    }
  }

  if (peak > 0.0f)
  {
    for (float &v : hist)
      v /= peak;
  }

  this->canvas->set_density_grid(hist, HIST_RES);
}

void BiomeLutEditorWidget::refresh_selected_entry_ui()
{
  const int  idx = this->canvas->selected_index();
  const bool valid = (idx >= 0 &&
                      idx < static_cast<int>(this->current_lut.entries.size()));

  this->entry_panel->setEnabled(valid);

  if (!valid)
  {
    this->entry_title_label->setText("Select a biome pin");
    this->entry_status_label->setText("Double-click canvas or drop from Library");
    return;
  }

  const auto &entry = this->current_lut.entries[idx];
  this->entry_title_label->setText(QString::fromStdString(entry.biome.label));

  const bool has_source = !entry.source_id.empty() &&
                          BiomeLibraryManager::get_instance().find_biome(
                              entry.source_id) != nullptr;

  if (entry.modified)
    this->entry_status_label->setText("Local override");
  else if (has_source)
    this->entry_status_label->setText("From library");
  else
    this->entry_status_label->setText("Embedded");

  this->sync_btn->setEnabled(has_source);

  this->syncing_ui = true;
  this->x_spin->setValue(entry.centroid.x);
  this->y_spin->setValue(entry.centroid.y);
  this->weight_spin->setValue(entry.weight);

  hmap::BiomeColors colors = entry.biome.colors;
  for (int r = 0; r < 7; ++r)
    if (this->role_swatches[r])
      this->role_swatches[r]->set_color(glm_to_qcolor(role_color_ref(colors, r)));

  this->syncing_ui = false;
}

void BiomeLutEditorWidget::write_lut_to_model(const BiomeLutData &data,
                                              bool                emit_undo_wrap)
{
  BaseNode *p_node = this->resolver ? this->resolver() : nullptr;
  if (!p_node)
    return;

  auto *attr = p_node->get_meta_group().current().find(A_LUT_JSON);
  if (!attr)
    return;

  auto *str_attr = attr->try_cast<meta::Attribute<std::string>>();
  if (!str_attr)
    return;

  if (emit_undo_wrap)
    Q_EMIT this->edit_started();

  str_attr->set_value(biome_lut_data_to_string(data));
  Q_EMIT this->value_changed();

  if (emit_undo_wrap)
    Q_EMIT this->edit_ended();
}

void BiomeLutEditorWidget::prompt_pick_biome_at(const glm::vec2 &pos, int replace_index)
{
  HsdMenu     menu("Pick Biome", this);
  const auto &biomes = BiomeLibraryManager::get_instance().get_biomes();

  if (biomes.empty())
    return;

  for (const auto &rec : biomes)
  {
    QPixmap px(14, 14);
    px.fill(glm_to_qcolor(get_biome_display_color(rec)));

    const QString text = QString::fromStdString(rec.biome.label) +
                         (rec.is_bundled ? "" : " (User)");
    QAction *act = menu.addAction(QIcon(px), text);
    act->setData(QString::fromStdString(rec.id));
  }

  QAction *chosen = menu.exec(QCursor::pos());
  if (!chosen)
    return;

  const std::string  id = chosen->data().toString().toStdString();
  const BiomeRecord *rec = BiomeLibraryManager::get_instance().find_biome(id);
  if (!rec)
    return;

  if (replace_index >= 0 &&
      replace_index < static_cast<int>(this->current_lut.entries.size()))
  {
    const float prev_w = this->current_lut.entries[replace_index].weight;
    this->current_lut.entries[replace_index] = make_lut_entry_from_record(*rec,
                                                                          pos,
                                                                          prev_w);
    this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ true);
    this->canvas->set_lut_data(this->current_lut);
    this->refresh_selected_entry_ui();
  }
  else
  {
    this->current_lut.entries.push_back(make_lut_entry_from_record(*rec, pos, 1.0f));
    this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ true);
    this->canvas->set_lut_data(this->current_lut);
    this->canvas->set_selected_index(static_cast<int>(this->current_lut.entries.size()) -
                                     1);
    this->refresh_selected_entry_ui();
  }
}

void BiomeLutEditorWidget::apply_color_edit(int role_index)
{
  const int idx = this->canvas->selected_index();
  if (idx < 0 || idx >= static_cast<int>(this->current_lut.entries.size()))
    return;

  auto        &entry = this->current_lut.entries[idx];
  glm::vec3   &target = role_color_ref(entry.biome.colors, role_index);
  const QColor initial = glm_to_qcolor(target);
  const QColor picked = ColorPickerDialog::get_color(
      initial,
      this,
      QString("Edit %1 Color — %2")
          .arg(ROLE_LABELS[role_index])
          .arg(QString::fromStdString(entry.biome.label)),
      /* alpha */ false);

  if (!picked.isValid() || picked == initial)
    return;

  target = qcolor_to_glm(picked);
  entry.modified = true;

  this->write_lut_to_model(this->current_lut, /* emit_undo_wrap */ true);
  this->canvas->set_lut_data(this->current_lut);
  this->refresh_selected_entry_ui();
}

} // namespace hesiod

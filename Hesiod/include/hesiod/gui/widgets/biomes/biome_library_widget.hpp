/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <array>
#include <string>

#include <QDialog>
#include <QListWidget>

#include "hesiod/model/biomes/biome_serialization.hpp"

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;

namespace hesiod
{

class BiomeLutCanvas;
class BiomeSwatchPreview;
class ColorSwatch;

/**
 * @class DraggableBiomeListWidget
 * @brief List widget whose biome items can be dragged directly onto any
 * BiomeMap node's 2D LUT canvas.
 */
class DraggableBiomeListWidget : public QListWidget
{
  Q_OBJECT

public:
  explicit DraggableBiomeListWidget(QWidget *parent = nullptr);

protected:
  void startDrag(Qt::DropActions supported_actions) override;
};

/**
 * @class BiomeLibraryWidget
 * @brief Non-modal global companion window for browsing, creating, editing,
 * importing/exporting, and dragging persistent biomes and 2D LUT templates.
 */
class BiomeLibraryWidget : public QDialog
{
  Q_OBJECT

public:
  explicit BiomeLibraryWidget(QWidget *parent = nullptr);
  ~BiomeLibraryWidget() override;

  void refresh_all();

protected:
  void closeEvent(QCloseEvent *event) override;
  void showEvent(QShowEvent *event) override;

private:
  void setup_layout();
  void setup_biomes_tab(QWidget *tab);
  void setup_luts_tab(QWidget *tab);

  void refresh_tag_filter();
  void refresh_biome_list();
  void load_biome_into_editor(const std::string &biome_id);
  void commit_current_biome_edit();

  void refresh_lut_list();
  void load_lut_preview(const std::string &lut_id);

  size_t      library_listener_token = 0;
  bool        syncing_ui = false;
  std::string active_biome_id;
  BiomeRecord active_record;
  std::string active_lut_id;

  // --- Biomes tab widgets

  QTabWidget               *tabs = nullptr;
  QLineEdit                *search_edit = nullptr;
  QComboBox                *tag_filter_combo = nullptr;
  DraggableBiomeListWidget *biome_list = nullptr;
  QPushButton              *new_biome_btn = nullptr;
  QPushButton              *dup_biome_btn = nullptr;
  QPushButton              *del_biome_btn = nullptr;
  QPushButton              *import_pack_btn = nullptr;
  QPushButton              *export_pack_btn = nullptr;

  QWidget            *editor_container = nullptr;
  QLabel             *readonly_banner = nullptr;
  BiomeSwatchPreview *swatch_preview = nullptr;
  QLineEdit          *name_edit = nullptr;
  QLineEdit          *tags_edit = nullptr;
  ColorSwatch        *display_color_swatch = nullptr;
  QTableWidget       *scalars_table = nullptr;
  QPushButton        *add_scalar_btn = nullptr;

  QComboBox      *surface_mode_combo = nullptr;
  QWidget        *gradient_panel = nullptr;
  QComboBox      *gradient_preset_combo = nullptr;
  QWidget        *texture_panel = nullptr;
  QLineEdit      *texture_path_edit = nullptr;
  QPushButton    *texture_browse_btn = nullptr;
  QDoubleSpinBox *texture_scale_spin = nullptr;

  std::array<ColorSwatch *, 7> role_swatches{};

  // --- LUT templates tab widgets

  QListWidget    *lut_list = nullptr;
  BiomeLutCanvas *lut_preview_canvas = nullptr;
  QLabel         *lut_info_label = nullptr;
  QPushButton    *del_lut_btn = nullptr;
};

} // namespace hesiod

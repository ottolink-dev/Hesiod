/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <array>
#include <functional>
#include <string>

#include <QWidget>

#include <glm/vec2.hpp>

#include "hesiod/model/biomes/biome_serialization.hpp"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QPushButton;
class QToolButton;

namespace hesiod
{

class BaseNode;
class BiomeLutCanvas;
class ColorSwatch;

/**
 * @class BiomeLutEditorWidget
 * @brief Node inspector widget for BiomeMap nodes: hosts the interactive 2D
 * BiomeLutCanvas, LUT template picker, quick biome insertion, local entry
 * editing (position, weight, 7 BiomeColors), and explicit Save/Sync with the
 * global BiomeLibraryManager.
 */
class BiomeLutEditorWidget : public QWidget
{
  Q_OBJECT

public:
  using NodeResolver = std::function<BaseNode *()>;

  explicit BiomeLutEditorWidget(NodeResolver resolver, QWidget *parent = nullptr);
  ~BiomeLutEditorWidget() override;

  static bool is_needed(const BaseNode &node);
  static bool is_hidden_attribute(const std::string &key);

  void sync_from_model();

signals:
  void edit_started();
  void value_changed();
  void edit_ended();
  void open_library_requested();

private:
  void setup_layout();
  void populate_template_combo();
  void refresh_selected_entry_ui();
  void refresh_density_overlay();

  void write_lut_to_model(const BiomeLutData &data, bool emit_undo_wrap);
  void prompt_pick_biome_at(const glm::vec2 &pos, int replace_index = -1);
  void apply_color_edit(int role_index);

  NodeResolver resolver;
  BiomeLutData current_lut;
  size_t       library_listener_token = 0;
  bool         syncing_ui = false;

  // --- Widgets

  QComboBox      *template_combo = nullptr;
  QPushButton    *save_template_btn = nullptr;
  QPushButton    *open_library_btn = nullptr;
  QCheckBox      *base_color_check = nullptr;
  QCheckBox      *density_overlay_check = nullptr;
  QPushButton    *add_biome_btn = nullptr;
  BiomeLutCanvas *canvas = nullptr;

  QFrame         *entry_panel = nullptr;
  QLabel         *entry_title_label = nullptr;
  QLabel         *entry_status_label = nullptr;
  QDoubleSpinBox *x_spin = nullptr;
  QDoubleSpinBox *y_spin = nullptr;
  QDoubleSpinBox *weight_spin = nullptr;
  QPushButton    *swap_btn = nullptr;
  QPushButton    *sync_btn = nullptr;
  QPushButton    *save_to_lib_btn = nullptr;
  QPushButton    *remove_btn = nullptr;

  std::array<ColorSwatch *, 7> role_swatches{};
};

} // namespace hesiod

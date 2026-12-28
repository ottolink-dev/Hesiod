/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <functional>
#include <string>

#include <QWidget>

#include "hesiod/model/nodes/biome_texture_node.hpp"

class QPushButton;
class QVBoxLayout;

namespace hesiod
{

class BaseNode;

/**
 * @class BiomeTextureEditorWidget
 * @brief Node inspector widget for BiomeTexture nodes: displays the per-biome
 * layer stack from the connected VirtualBiomeField with inline Gradient / PNG /
 * Palette overrides, drag-and-drop PNG assignment, solo preview toggle, and
 * dynamic VirtualTexture override port toggles.
 */
class BiomeTextureEditorWidget : public QWidget
{
  Q_OBJECT

public:
  using NodeResolver = std::function<BaseNode *()>;

  explicit BiomeTextureEditorWidget(NodeResolver resolver, QWidget *parent = nullptr);
  ~BiomeTextureEditorWidget() override = default;

  static bool is_needed(const BaseNode &node);
  static bool is_hidden_attribute(const std::string &key);

  void sync_from_model();

signals:
  void edit_started();
  void value_changed();
  void edit_ended();

private:
  void setup_layout();
  void rebuild_layer_rows();
  void commit_overrides(bool emit_undo_wrap);

  NodeResolver              resolver;
  BiomeTextureOverridesData current_overrides;
  bool                      syncing_ui = false;
  std::string               expanded_biome_id;

  QPushButton *expose_all_btn = nullptr;
  QVBoxLayout *rows_layout = nullptr;
};

} // namespace hesiod

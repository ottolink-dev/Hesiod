/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <functional>
#include <memory>

#include <QString>
#include <QWidget>

#include <glm/vec2.hpp>

#include "meta_qt/ui/control.hpp"

namespace hesiod
{

class BaseNode;

/// Live snapshot of a Remap node's active mode and input/output value ranges.
struct RemapDisplayInfo
{
  glm::vec2 target_range = {0.f, 1.f};
  bool      inverse = false;
  bool      clamp_and_normalize = false;
  float     multiplier = 2.5f;
  bool      smooth_transition = true;

  bool      has_input = false;
  glm::vec2 input_range = {0.f, 0.f};

  bool      has_output = false;
  glm::vec2 output_range = {0.f, 0.f};
};

/// Read the active mode and live input/output ranges from a Remap node.
RemapDisplayInfo read_remap_display_info(const BaseNode &node);

/// Format a [min, max] range with the given decimal precision.
QString format_remap_range(const glm::vec2 &range, int precision = 3);

/** @brief Active mode and live input/output range readout for the Remap node.
 *
 * Sits in the node's properties panel above the editable parameter sections,
 * styled to match the active panel design (section card in industrial design,
 * flat container in stock design). Owns no model state and refreshes via
 * sync_from_model().
 */
class RemapRangeWidget : public QWidget
{
  Q_OBJECT

public:
  /// Returns the node the widget reflects, or nullptr once it is gone.
  using NodeResolver = std::function<BaseNode *()>;

  RemapRangeWidget(NodeResolver                resolver,
                   const meta::qt::RowContext &row_context,
                   bool                        as_card,
                   QWidget                    *parent = nullptr);
  ~RemapRangeWidget() override;

  /// True for Remap nodes.
  static bool is_needed(const BaseNode &node);

  /// Refresh the active mode badges and live input/output ranges from the model.
  void sync_from_model();

  QString mode_text() const;
  bool    is_inverse_badge_visible() const;
  QString input_range_text() const;
  QString output_range_text() const;
  QString mapping_text() const;

protected:
  void paintEvent(QPaintEvent *event) override;

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

} // namespace hesiod

/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <format>

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>

#include "highmap/virtual_array/virtual_array.hpp"

#include "meta/core/attribute_container.hpp"
#include "meta_qt/ui/design_registry.hpp"
#include "meta_qt/ui/theme.hpp"

#include "hesiod/gui/widgets/node_widgets/remap_range_widget.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

namespace
{

constexpr const char *P_INPUT = "input";
constexpr const char *P_OUTPUT = "output";

constexpr const char *A_REMAP = "remap";
constexpr const char *A_INVERSE = "inverse";
constexpr const char *A_CLAMP_AND_NORMALIZE = "clamp_and_normalize";
constexpr const char *A_MULTIPLIER = "multiplier";
constexpr const char *A_SMOOTH_TRANSITION = "smooth_transition";

QString pill_stylesheet(const QColor &bg, const QColor &fg, const QColor &border)
{
  return QString("QLabel {"
                 "  background-color: %1;"
                 "  color: %2;"
                 "  border: 1px solid %3;"
                 "  border-radius: 4px;"
                 "  padding: 2px 6px;"
                 "}")
      .arg(bg.name(QColor::HexArgb),
           fg.name(QColor::HexArgb),
           border.name(QColor::HexArgb));
}

} // namespace

RemapDisplayInfo read_remap_display_info(const BaseNode &node)
{
  RemapDisplayInfo info;

  const auto &container = node.get_meta_group().current();

  if (container.find(A_REMAP))
    info.target_range = container.value<glm::vec2>(A_REMAP);

  if (container.find(A_INVERSE))
    info.inverse = container.value<bool>(A_INVERSE);

  if (container.find(A_CLAMP_AND_NORMALIZE))
    info.clamp_and_normalize = container.value<bool>(A_CLAMP_AND_NORMALIZE);

  if (container.find(A_MULTIPLIER))
    info.multiplier = container.value<float>(A_MULTIPLIER);

  if (container.find(A_SMOOTH_TRANSITION))
    info.smooth_transition = container.value<bool>(A_SMOOTH_TRANSITION);

  const auto *p_in = node.get_value_ref<hmap::VirtualArray>(P_INPUT);
  const auto *p_out = node.get_value_ref<hmap::VirtualArray>(P_OUTPUT);

  if (p_in && !p_in->empty())
  {
    info.has_input = true;
    info.input_range = p_in->range(node.cfg().cm_cpu);
  }

  if (info.has_input && p_out && !p_out->empty())
  {
    info.has_output = true;
    info.output_range = p_out->range(node.cfg().cm_cpu);
  }

  return info;
}

QString format_remap_range(const glm::vec2 &range, int precision)
{
  if (precision == 2)
    return QString::fromStdString(std::format("[{:.2f}, {:.2f}]", range.x, range.y));

  return QString::fromStdString(std::format("[{:.3f}, {:.3f}]", range.x, range.y));
}

// =====================================
// RemapRangeWidget
// =====================================

struct RemapRangeWidget::Impl
{
  NodeResolver           resolver;
  const meta::qt::Theme *theme = nullptr;
  bool                   as_card = false;

  QLabel *mode_badge = nullptr;
  QLabel *inverse_badge = nullptr;
  QLabel *mode_detail_label = nullptr;
  QLabel *input_range_label = nullptr;
  QLabel *output_range_label = nullptr;
  QLabel *mapping_label = nullptr;

  BaseNode *node() const { return this->resolver ? this->resolver() : nullptr; }

  void sync();
};

void RemapRangeWidget::Impl::sync()
{
  BaseNode *p_node = this->node();
  if (!p_node)
    return;

  const RemapDisplayInfo info = read_remap_display_info(*p_node);
  const meta::qt::Theme &t = *this->theme;

  // --- Mode badges

  if (info.clamp_and_normalize)
  {
    this->mode_badge->setText("Clamp & Normalize");
    QColor bg = t.accent;
    bg.setAlpha(48);
    QColor border = t.accent;
    border.setAlpha(160);
    this->mode_badge->setStyleSheet(pill_stylesheet(bg, t.ink_primary, border));

    const std::string transition = info.smooth_transition ? "Smooth" : "Hard";
    this->mode_detail_label->setText(QString::fromStdString(
        std::format("±{:.2f}σ · {}", info.multiplier, transition)));
    this->mode_detail_label->setVisible(true);
  }
  else
  {
    this->mode_badge->setText("Linear Remap");
    this->mode_badge->setStyleSheet(
        pill_stylesheet(t.field, t.ink_primary, t.field_border));
    this->mode_detail_label->setVisible(false);
  }

  this->inverse_badge->setVisible(info.inverse);

  // --- Measured ranges

  if (info.has_input)
  {
    this->input_range_label->setText(format_remap_range(info.input_range, 3));
    this->input_range_label->setStyleSheet(
        QString("color: %1;").arg(t.ink_primary.name()));
  }
  else
  {
    this->input_range_label->setText("Not connected");
    this->input_range_label->setStyleSheet(QString("color: %1;").arg(t.ink_dim.name()));
  }

  if (info.has_output)
  {
    this->output_range_label->setText(format_remap_range(info.output_range, 3));
    this->output_range_label->setStyleSheet(
        QString("color: %1;").arg(t.ink_primary.name()));
  }
  else
  {
    this->output_range_label->setText("—");
    this->output_range_label->setStyleSheet(QString("color: %1;").arg(t.ink_dim.name()));
  }

  // --- Target mapping direction

  const float dst_a = info.inverse ? info.target_range.y : info.target_range.x;
  const float dst_b = info.inverse ? info.target_range.x : info.target_range.y;

  const std::string src_text = info.clamp_and_normalize
                                   ? std::format("μ ± {:.2f}σ", info.multiplier)
                                   : "[min, max]";

  const std::string mapping_text = std::format("{} → [{:.3f}, {:.3f}]",
                                               src_text,
                                               dst_a,
                                               dst_b);

  this->mapping_label->setText(QString::fromStdString(mapping_text));
}

RemapRangeWidget::RemapRangeWidget(NodeResolver                resolver,
                                   const meta::qt::RowContext &row_context,
                                   bool                        as_card,
                                   QWidget                    *parent)
    : QWidget(parent), impl(std::make_unique<Impl>())
{
  Logger::log()->trace("RemapRangeWidget::RemapRangeWidget");

  this->impl->resolver = std::move(resolver);
  this->impl->theme = row_context.theme ? row_context.theme
                                        : &meta::qt::ThemeRegistry::instance().fallback();
  this->impl->as_card = as_card;

  this->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

  const meta::qt::Theme &t = *this->impl->theme;

  auto *layout = new QVBoxLayout(this);
  layout->setSpacing(6);

  if (as_card)
  {
    const meta::qt::Metrics &m = t.metrics;
    layout->setContentsMargins(m.section_card_margin + m.section_body_padding_x_narrow,
                               m.section_card_gap / 2 + m.section_body_padding_y,
                               m.section_card_margin + m.section_body_padding_x_narrow,
                               m.section_card_gap / 2 + m.section_body_padding_y);
  }
  else
  {
    layout->setContentsMargins(0, 4, 0, 4);
  }

  // --- Active mode header

  auto *header_row = new QHBoxLayout();
  header_row->setContentsMargins(0, 0, 0, 0);
  header_row->setSpacing(6);

  this->impl->mode_badge = new QLabel(this);
  this->impl->mode_badge->setFont(meta::qt::ui_font(11, true));

  this->impl->inverse_badge = new QLabel("Inverted", this);
  this->impl->inverse_badge->setFont(meta::qt::ui_font(11, true));
  {
    QColor inv_color("#FFB86C");
    QColor bg = inv_color;
    bg.setAlpha(48);
    QColor border = inv_color;
    border.setAlpha(160);
    this->impl->inverse_badge->setStyleSheet(pill_stylesheet(bg, t.ink_primary, border));
  }

  this->impl->mode_detail_label = new QLabel(this);
  this->impl->mode_detail_label->setFont(meta::qt::mono_font(10));
  this->impl->mode_detail_label->setStyleSheet(
      QString("color: %1;").arg(t.ink_secondary.name()));

  header_row->addWidget(this->impl->mode_badge);
  header_row->addWidget(this->impl->inverse_badge);
  header_row->addStretch(1);
  header_row->addWidget(this->impl->mode_detail_label);

  layout->addLayout(header_row);

  // --- Value ranges grid

  auto *grid = new QGridLayout();
  grid->setContentsMargins(0, 0, 0, 0);
  grid->setHorizontalSpacing(8);
  grid->setVerticalSpacing(3);

  auto make_key_label = [this, &t](const QString &text)
  {
    auto *label = new QLabel(text, this);
    label->setFont(meta::qt::ui_font(11));
    label->setStyleSheet(QString("color: %1;").arg(t.ink_secondary.name()));
    return label;
  };

  auto make_value_label = [this, &t]()
  {
    auto *label = new QLabel(this);
    label->setFont(meta::qt::mono_font(11));
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    label->setStyleSheet(QString("color: %1;").arg(t.ink_primary.name()));
    return label;
  };

  this->impl->input_range_label = make_value_label();
  this->impl->output_range_label = make_value_label();
  this->impl->mapping_label = make_value_label();
  this->impl->mapping_label->setStyleSheet(
      QString("color: %1;").arg(t.ink_secondary.name()));

  grid->addWidget(make_key_label("Input Range"), 0, 0);
  grid->addWidget(this->impl->input_range_label, 0, 1);

  grid->addWidget(make_key_label("Output Range"), 1, 0);
  grid->addWidget(this->impl->output_range_label, 1, 1);

  grid->addWidget(make_key_label("Mapping"), 2, 0);
  grid->addWidget(this->impl->mapping_label, 2, 1);

  grid->setColumnStretch(1, 1);

  layout->addLayout(grid);

  this->sync_from_model();
}

RemapRangeWidget::~RemapRangeWidget() = default;

bool RemapRangeWidget::is_needed(const BaseNode &node)
{
  return node.get_node_type() == "Remap";
}

void RemapRangeWidget::sync_from_model() { this->impl->sync(); }

QString RemapRangeWidget::mode_text() const { return this->impl->mode_badge->text(); }

bool RemapRangeWidget::is_inverse_badge_visible() const
{
  return !this->impl->inverse_badge->isHidden();
}

QString RemapRangeWidget::input_range_text() const
{
  return this->impl->input_range_label->text();
}

QString RemapRangeWidget::output_range_text() const
{
  return this->impl->output_range_label->text();
}

QString RemapRangeWidget::mapping_text() const
{
  return this->impl->mapping_label->text();
}

void RemapRangeWidget::paintEvent(QPaintEvent *)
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

} // namespace hesiod

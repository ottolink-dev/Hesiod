/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <format>

#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

#include "meta_qt/ui/theme.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/graph/data_preview.hpp"
#include "hesiod/gui/widgets/graph/graph_node_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/node_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/remap_range_widget.hpp"
#include "hesiod/logger.hpp"

namespace hesiod
{

namespace
{

QString badge_style(const QColor &bg, const QColor &fg, const QColor &border)
{
  return QString("QLabel {"
                 "  background-color: %1;"
                 "  color: %2;"
                 "  border: 1px solid %3;"
                 "  border-radius: 3px;"
                 "  padding: 1px 4px;"
                 "}")
      .arg(bg.name(QColor::HexArgb),
           fg.name(QColor::HexArgb),
           border.name(QColor::HexArgb));
}

} // namespace

RemapNodeWidget::RemapNodeWidget(std::weak_ptr<BaseNode>   model,
                                 QPointer<GraphNodeWidget> p_gnw,
                                 const std::string        &msg,
                                 QWidget                  *parent)
    : NodeWidget(model, p_gnw, msg, parent)
{
  Logger::log()->trace("RemapNodeWidget::RemapNodeWidget");

  if (!this->layout)
    return;

  const AppSettings::Colors &colors = HSD_CTX.app_settings.colors;
  const int                  w = HSD_CTX.app_settings.node_editor.preview_w;

  this->info_widget = new QWidget(this);
  this->info_widget->setFixedWidth(w);
  this->info_widget->setStyleSheet(QString("QWidget#remap_info_panel {"
                                           "  background-color: %1;"
                                           "  border-top: 1px solid %2;"
                                           "}")
                                       .arg(colors.bg_deep.name(), colors.border.name()));
  this->info_widget->setObjectName("remap_info_panel");

  auto *info_layout = new QVBoxLayout(this->info_widget);
  info_layout->setContentsMargins(4, 4, 4, 4);
  info_layout->setSpacing(2);

  // --- Mode badges row

  auto *badge_row = new QHBoxLayout();
  badge_row->setContentsMargins(0, 0, 0, 0);
  badge_row->setSpacing(4);

  this->mode_badge = new QLabel(this->info_widget);
  this->mode_badge->setFont(meta::qt::ui_font(9, true));

  this->inverse_badge = new QLabel("INV", this->info_widget);
  this->inverse_badge->setFont(meta::qt::ui_font(9, true));
  {
    QColor bg = colors.building;
    bg.setAlpha(48);
    QColor border = colors.building;
    border.setAlpha(180);
    this->inverse_badge->setStyleSheet(badge_style(bg, colors.text_primary, border));
  }

  badge_row->addWidget(this->mode_badge);
  badge_row->addWidget(this->inverse_badge);
  badge_row->addStretch(1);

  info_layout->addLayout(badge_row);

  // --- Input / Output ranges

  QFont mono = meta::qt::mono_font(9);

  this->input_label = new QLabel(this->info_widget);
  this->input_label->setFont(mono);
  this->input_label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

  this->output_label = new QLabel(this->info_widget);
  this->output_label->setFont(mono);
  this->output_label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

  info_layout->addWidget(this->input_label);
  info_layout->addWidget(this->output_label);

  this->layout->addWidget(this->info_widget);

  this->update_display();
}

void RemapNodeWidget::on_compute_finished()
{
  if (this->data_preview)
    this->data_preview->update_preview();

  this->update_display();
}

QSize RemapNodeWidget::sizeHint() const
{
  const QSize base = NodeWidget::sizeHint();
  const int   extra_h = this->info_widget ? this->info_widget->sizeHint().height() : 0;
  return QSize(base.width(), base.height() + extra_h);
}

QString RemapNodeWidget::mode_text() const
{
  return this->mode_badge ? this->mode_badge->text() : QString();
}

bool RemapNodeWidget::is_inverse_badge_visible() const
{
  return this->inverse_badge && !this->inverse_badge->isHidden();
}

QString RemapNodeWidget::input_range_text() const
{
  return this->input_label ? this->input_label->text() : QString();
}

QString RemapNodeWidget::output_range_text() const
{
  return this->output_label ? this->output_label->text() : QString();
}

void RemapNodeWidget::update_display()
{
  if (!this->info_widget)
    return;

  const AppSettings::Colors &colors = HSD_CTX.app_settings.colors;

  auto m = this->model.lock();
  if (!m)
  {
    this->mode_badge->setText("REMAP");
    this->inverse_badge->setVisible(false);
    this->input_label->setText("In  —");
    this->output_label->setText("Out —");
    return;
  }

  const RemapDisplayInfo info = read_remap_display_info(*m);

  // --- Mode badges

  if (info.clamp_and_normalize)
  {
    this->mode_badge->setText("CLAMP+NORM");
    QColor bg = colors.accent;
    bg.setAlpha(72);
    QColor border = colors.accent;
    border.setAlpha(200);
    this->mode_badge->setStyleSheet(badge_style(bg, colors.text_primary, border));
  }
  else
  {
    this->mode_badge->setText("REMAP");
    this->mode_badge->setStyleSheet(
        badge_style(colors.bg_primary, colors.text_secondary, colors.border));
  }

  this->inverse_badge->setVisible(info.inverse);

  // --- Range labels

  const QString primary_style = QString("color: %1; background: transparent;")
                                    .arg(colors.text_primary.name());
  const QString muted_style = QString("color: %1; background: transparent;")
                                  .arg(colors.text_secondary.name());

  if (info.has_input)
  {
    this->input_label->setText("In  " + format_remap_range(info.input_range, 2));
    this->input_label->setStyleSheet(primary_style);
  }
  else
  {
    this->input_label->setText("In  —");
    this->input_label->setStyleSheet(muted_style);
  }

  if (info.has_output)
  {
    this->output_label->setText("Out " + format_remap_range(info.output_range, 2));
    this->output_label->setStyleSheet(primary_style);
  }
  else
  {
    this->output_label->setText("Out —");
    this->output_label->setStyleSheet(muted_style);
  }

  // --- Tooltip with full precision and mode summary

  const float dst_a = info.inverse ? info.target_range.y : info.target_range.x;
  const float dst_b = info.inverse ? info.target_range.x : info.target_range.y;

  std::string tip = info.clamp_and_normalize
                        ? std::format("Mode: Clamp & Normalize (±{:.2f}σ, {})",
                                      info.multiplier,
                                      info.smooth_transition ? "smooth" : "hard")
                        : "Mode: Linear Remap";

  if (info.inverse)
    tip += " [Inverted]";

  tip += "\nInput:  ";
  tip += info.has_input ? format_remap_range(info.input_range, 3).toStdString()
                        : "not connected";

  tip += "\nOutput: ";
  tip += info.has_output ? format_remap_range(info.output_range, 3).toStdString() : "—";

  tip += std::format("\nTarget: [{:.3f}, {:.3f}]", dst_a, dst_b);

  this->info_widget->setToolTip(QString::fromStdString(tip));
}

} // namespace hesiod

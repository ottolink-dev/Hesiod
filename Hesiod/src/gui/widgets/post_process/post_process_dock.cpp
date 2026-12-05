/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <optional>
#include <string>
#include <vector>

#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include "meta/core/attribute.hpp"
#include "meta/core/attribute_container.hpp"
#include "meta/core/container_group.hpp"
#include "meta/metadata/keys.hpp"
#include "meta_common.hpp"
#include "meta_qt/designs/industrial/section.hpp"
#include "meta_qt/meta_widget.hpp"
#include "meta_qt/ui/design_registry.hpp"
#include "meta_qt/ui/theme.hpp"

#include "hesiod/gui/motion/motion.hpp"
#include "hesiod/gui/widgets/post_process/post_dock_metrics.hpp"
#include "hesiod/gui/widgets/post_process/post_effect_chip.hpp"
#include "hesiod/gui/widgets/post_process/post_effect_glyph.hpp"
#include "hesiod/gui/widgets/post_process/post_effect_tray.hpp"
#include "hesiod/gui/widgets/post_process/post_process_dock.hpp"
#include "hesiod/gui/widgets/post_process/post_stage_label.hpp"
#include "hesiod/gui/widgets/post_process/post_stage_row.hpp"
#include "hesiod/gui/widgets/post_process/post_stage_scope.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

namespace
{

/** @brief The panel's theme, with a range bar drawn the way a slider row is.
 *
 * Meta's range bar still has the raised metal thumbs and the dark well the
 * slider rows had before they went flat. The colors it reads are only read by
 * it, so a copy of the theme with those set to the slider row's own makes the
 * range stage sit with the rest of the chain: the field's surface for the
 * well, its outline for the edge, flat gray thumbs without the grip.
 */
meta::qt::Theme range_theme_from(const meta::qt::Theme &theme)
{
  meta::qt::Theme range = theme;

  range.rail_well = theme.field;
  range.hairline = theme.slider_field_border;

  const QColor thumb = mix_colors(theme.field, theme.ink_primary, post_dock::THUMB_INK);
  range.thumb_top = thumb;
  range.thumb_bottom = thumb;
  range.thumb_border = with_alpha(thumb, 0.0);
  range.thumb_grip = thumb;

  // the stretch between the thumbs, at the strength of a slider's level mark
  range.rail_fill_alpha = theme.level_mark_alpha;

  return range;
}

QString rgba(const QColor &color)
{
  return QString("rgba(%1, %2, %3, %4)")
      .arg(color.red())
      .arg(color.green())
      .arg(color.blue())
      .arg(color.alphaF(), 0, 'f', 3);
}

/** @brief Calm a range row's preset buttons (Full, Center, [0, 1]).
 *
 * The design dresses them as raised boxes with an outline that turns to the
 * accent under the pointer. Here they are plates of the ink over the card, as
 * the stepper's and the toolbars' buttons are, a shade deeper under the
 * pointer. Appended to the row's own sheet, so these rules win over the
 * design's without touching anything else in it.
 */
void calm_preset_buttons(QWidget &row, const meta::qt::Theme &theme)
{
  const QList<QPushButton *> buttons = row.findChildren<QPushButton *>();
  if (buttons.isEmpty())
    return;

  for (QPushButton *button : buttons)
    if (button && !button->property("preset_name").isValid())
      button->setFixedHeight(post_dock::PRESET_HEIGHT);

  const QString radius = QString::number(post_dock::PRESET_RADIUS);

  row.setStyleSheet(
      row.styleSheet() +
      QString(" #IndustrialEditor QPushButton { color: %1; background: %2;"
              " border: none; border-radius: %5px; padding: 2px 8px; }"
              " #IndustrialEditor QPushButton:hover { color: %3; background: %4; }"
              " #IndustrialEditor QPushButton:pressed { background: %6; }"
              " #IndustrialEditor QPushButton:checked { color: %3; background: %4; }"
              " #IndustrialEditor QPushButton:disabled { color: %7;"
              " background: transparent; }")
          .arg(theme.ink_secondary.name(),
               rgba(with_alpha(theme.ink_primary, post_dock::PRESET_PLATE)),
               theme.ink_primary.name(),
               rgba(with_alpha(theme.ink_primary, post_dock::PRESET_HOVER)),
               radius,
               rgba(with_alpha(theme.ink_primary, post_dock::PRESET_PRESS)),
               theme.ink_dim.name()));
}

} // namespace

// =====================================
// PostProcessDock
// =====================================

struct PostProcessDock::Impl
{
  struct Stage
  {
    PostEffect                          effect;
    meta::qt::industrial::ClipBox      *clip = nullptr;
    PostStageRow                       *row = nullptr;
    PostEffectChip                     *chip = nullptr;
    QVariantAnimation                  *reveal = nullptr;
    std::vector<meta::qt::MetaWidget *> rows;
    bool                                shown = false;
  };

  PostProcessDock       *q = nullptr;
  NodeResolver           resolver;
  std::string            design;
  meta::qt::RowContext   ctx;
  const meta::qt::Theme *theme = nullptr;
  bool                   as_card = false;

  /// What the range stages are drawn with, see range_theme_from().
  meta::qt::Theme range_theme;

  PostEffectTray *tray = nullptr;
  QVBoxLayout    *stage_layout = nullptr;

  /// Container the stages are bound to; a node switching to another rebuilds.
  std::string        container_name;
  std::vector<Stage> stages;

  /// The stage whose own row is being dragged, see sync().
  std::optional<PostEffect> editing;

  meta::AttributeContainer *container() const
  {
    BaseNode *p_node = this->resolver ? this->resolver() : nullptr;
    return p_node ? &p_node->get_meta_group().current() : nullptr;
  }

  Stage *find(PostEffect effect)
  {
    for (Stage &stage : this->stages)
      if (stage.effect == effect)
        return &stage;

    return nullptr;
  }

  void rebuild();
  void sync();
  void add_stage(meta::AttributeContainer &container, PostEffect effect);
  void add_row(Stage                      &stage,
               meta::AttributeContainer   &container,
               const char                 *key,
               const meta::qt::RowContext *row_context = nullptr);
  void add_range(Stage &stage, meta::AttributeContainer &container, const char *key);
  void set_effect(PostEffect effect, bool active);
  void set_shown(Stage &stage, bool shown, bool animate);
  void refresh_scope(PostEffect effect);
  void refresh_chain();

  void begin_stage_edit(PostEffect effect);
  void end_stage_edit(PostEffect effect);
};

void PostProcessDock::Impl::rebuild()
{
  for (Stage &stage : this->stages)
  {
    stage.reveal->stop();
    stage.clip->hide();
    stage.clip->deleteLater();
  }

  this->stages.clear();
  this->tray->clear();
  this->editing.reset();
  this->container_name.clear();

  // the panel's theme may have changed since the last build (a theme switch
  // restyles it in place), and the range stages copy theirs from it
  this->range_theme = range_theme_from(*this->theme);

  BaseNode *p_node = this->resolver ? this->resolver() : nullptr;
  if (!p_node)
  {
    this->q->hide();
    return;
  }

  meta::ContainerGroup &group = p_node->get_meta_group();
  this->container_name = group.current_container_name().value_or(std::string{});

  meta::AttributeContainer &container = group.current();

  for (const PostEffectInfo &info : post_effect_catalog())
    if (has_post_effect(container, info.effect))
      this->add_stage(container, info.effect);

  // a node can offer the chain in one container and not in another
  this->q->setVisible(!this->stages.empty());
  this->refresh_chain();
}

void PostProcessDock::Impl::add_stage(meta::AttributeContainer &container,
                                      PostEffect                effect)
{
  Stage stage;
  stage.effect = effect;
  stage.row = new PostStageRow(effect, *this->theme, nullptr);

  switch (effect)
  {
  case PostEffect::MIX:
    this->add_row(stage, container, post_keys::MIX_METHOD);
    this->add_row(stage, container, post_keys::MIX);
    break;

  case PostEffect::NORMALIZE_DURING_PROCESSING:
  {
    std::string label = post_effect_info(effect).name;
    if (const auto *p_attr = container.find(post_keys::NORMALIZE_DURING_PROCESSING))
      label = meta::common::try_get<std::string>(*p_attr, meta::keys::ui::label, label);

    stage.row->content->addWidget(
        new PostStageLabel(QString::fromStdString(label), *this->theme, stage.row));
    break;
  }

  case PostEffect::INVERT:
  {
    std::string label = post_effect_info(effect).name;
    if (const auto *p_attr = container.find(post_keys::INVERSE))
      label = meta::common::try_get<std::string>(*p_attr, meta::keys::ui::label, label);

    stage.row->content->addWidget(
        new PostStageLabel(QString::fromStdString(label), *this->theme, stage.row));
    break;
  }

  case PostEffect::GAMMA:
    this->add_row(stage, container, post_keys::GAMMA);
    break;
  case PostEffect::GAIN:
    this->add_row(stage, container, post_keys::GAIN);
    break;

  case PostEffect::SMOOTHING:
    this->add_row(stage, container, post_keys::SMOOTHING_RADIUS);
    break;

  case PostEffect::REMAP:
    this->add_range(stage, container, post_keys::REMAP);
    break;
  case PostEffect::SATURATE:
    this->add_range(stage, container, post_keys::SATURATE);
    break;
  }

  // --- the reveal. Cropped rather than squeezed, as the sections do it: the
  // stage keeps its full height throughout and only the window onto it moves.
  stage.clip = new meta::qt::industrial::ClipBox(this->q);
  stage.clip->set_body(stage.row);
  this->stage_layout->addWidget(stage.clip);

  stage.reveal = new QVariantAnimation(stage.clip);
  stage.reveal->setDuration(motion::section_in);
  stage.reveal->setEasingCurve(motion::enter());

  auto *clip = stage.clip;
  QObject::connect(stage.reveal,
                   &QVariantAnimation::valueChanged,
                   clip,
                   [clip](const QVariant &value) { clip->set_reveal(value.toInt()); });

  QObject::connect(stage.reveal,
                   &QVariantAnimation::finished,
                   clip,
                   [this, effect]()
                   {
                     Stage *p_stage = this->find(effect);
                     if (!p_stage)
                       return;

                     if (!p_stage->shown)
                     {
                       p_stage->clip->hide();
                       return;
                     }

                     // track the body from here on, a range bar's height is
                     // its own business
                     p_stage->clip->follow_body();

                     // in the flow of a list the dock comes last, and a stage
                     // can open past the edge of what is on screen
                     for (QWidget *w = p_stage->clip->parentWidget(); w;
                          w = w->parentWidget())
                       if (auto *area = qobject_cast<QScrollArea *>(w))
                       {
                         area->ensureWidgetVisible(p_stage->clip, 0, 12);
                         break;
                       }
                   });

  // --- the two ways in and out: the tray toggle, and the stage's own scope
  stage.chip = this->tray->add_chip(effect);

  QObject::connect(stage.chip,
                   &QAbstractButton::clicked,
                   this->q,
                   [this, effect](bool checked) { this->set_effect(effect, checked); });

  QObject::connect(stage.row->scope,
                   &QAbstractButton::clicked,
                   this->q,
                   [this, effect]() { this->set_effect(effect, false); });

  stage.row->fill_menu = [this, effect](QMenu &menu)
  {
    const QString name = QString::fromStdString(post_effect_info(effect).name);
    menu.addAction(QObject::tr("Remove %1").arg(name),
                   this->q,
                   [this, effect]() { this->set_effect(effect, false); });
  };

  const bool active = is_post_effect_active(container, effect);
  this->stages.push_back(std::move(stage));
  this->set_shown(this->stages.back(), active, /* animate */ false);
  this->refresh_scope(effect);
}

void PostProcessDock::Impl::add_row(Stage                      &stage,
                                    meta::AttributeContainer   &container,
                                    const char                 *key,
                                    const meta::qt::RowContext *row_context)
{
  meta::AbstractAttribute *p_attr = container.find(key);
  if (!p_attr)
    return;

  meta::qt::MetaWidget *widget = meta::qt::render_row(p_attr,
                                                      this->design,
                                                      row_context ? *row_context
                                                                  : this->ctx,
                                                      stage.row);
  if (!widget)
    return;

  if (const std::string tip = meta::common::try_get<std::string>(*p_attr,
                                                                 meta::keys::ui::tooltip,
                                                                 "");
      !tip.empty())
    widget->setToolTip(QString::fromStdString(tip));

  stage.row->content->addWidget(widget);
  stage.rows.push_back(widget);

  const PostEffect effect = stage.effect;

  QObject::connect(widget,
                   &meta::qt::MetaWidget::edit_started,
                   this->q,
                   [this, effect]() { this->begin_stage_edit(effect); });

  QObject::connect(widget,
                   &meta::qt::MetaWidget::value_changed,
                   this->q,
                   [this, effect]()
                   {
                     this->refresh_scope(effect);
                     Q_EMIT this->q->value_changed();
                   });

  QObject::connect(widget,
                   &meta::qt::MetaWidget::edit_ended,
                   this->q,
                   [this, effect]() { this->end_stage_edit(effect); });
}

void PostProcessDock::Impl::add_range(Stage                    &stage,
                                      meta::AttributeContainer &container,
                                      const char               *key)
{
  // The row is the one a range has anywhere else in the panel: its label, the
  // bar and the presets. The attribute asks for it without the On/Off toggle,
  // being in the chain is that switch.
  meta::qt::RowContext range_ctx = this->ctx;
  range_ctx.theme = &this->range_theme;

  const size_t before = stage.rows.size();
  this->add_row(stage, container, key, &range_ctx);
  if (stage.rows.size() == before)
    return;

  // That row puts its label on a line of its own, above the bar. Say where
  // that line is, so the scope sits level with the label and not with the
  // middle of a much taller row.
  meta::qt::MetaWidget *widget = stage.rows.back();
  if (!widget)
    return;

  calm_preset_buttons(*widget, *this->theme);

  QLabel *label = widget->findChild<QLabel *>();

  // the label in the column a slider row's label starts in, inside its field
  if (label)
    label->setIndent(this->theme->metrics.slider_label_inset);

  if (label && widget->layout())
    widget->setProperty(post_dock::HEAD_CENTRE_PROPERTY,
                        widget->layout()->contentsMargins().top() +
                            label->sizeHint().height() / 2);
}

void PostProcessDock::Impl::begin_stage_edit(PostEffect effect)
{
  // A range row announces an edit with every step of a drag. The host takes
  // its undo snapshot when an edit starts, so only the first one counts.
  if (this->editing && *this->editing == effect)
    return;

  this->editing = effect;
  Q_EMIT this->q->edit_started();
}

void PostProcessDock::Impl::end_stage_edit(PostEffect effect)
{
  // A stage is taken out by removing it, never by dialling it back to a value
  // that does nothing: a Gamma dragged through 1, or reset to it with a
  // double-click, would otherwise vanish from under the pointer. Pin it while
  // this is still the same edit, so the pin lands in the same undo step.
  if (meta::AttributeContainer *p_container = this->container())
    if (!is_post_effect_active(*p_container, effect))
      set_post_effect_active(*p_container, effect, true);

  this->editing.reset();
  this->refresh_scope(effect);
  Q_EMIT this->q->edit_ended();
}

void PostProcessDock::Impl::set_effect(PostEffect effect, bool active)
{
  meta::AttributeContainer *p_container = this->container();
  Stage                    *p_stage = this->find(effect);
  if (!p_container || !p_stage)
    return;

  if (is_post_effect_active(*p_container, effect) != active)
  {
    Q_EMIT this->q->edit_started();
    set_post_effect_active(*p_container, effect, active);
  }
  else
  {
    // the model already agrees, only the dock was out of step
    this->set_shown(*p_stage, active, false);
    this->refresh_chain();
    return;
  }

  for (meta::qt::MetaWidget *widget : p_stage->rows)
    widget->sync_widget_from_model();

  this->refresh_scope(effect);
  this->set_shown(*p_stage, active, /* animate */ true);
  this->refresh_chain();

  Q_EMIT this->q->value_changed();
  Q_EMIT this->q->edit_ended();
}

void PostProcessDock::Impl::set_shown(Stage &stage, bool shown, bool animate)
{
  stage.shown = shown;

  {
    const QSignalBlocker blocker(stage.chip);
    stage.chip->setChecked(shown);
  }

  stage.reveal->stop();

  // with interface animations off a stage is simply there, or gone
  if (!motion::enabled())
    animate = false;

  if (!animate)
  {
    if (shown)
    {
      stage.clip->show();
      stage.clip->follow_body();
    }
    else
    {
      stage.clip->set_reveal(0);
      stage.clip->hide();
    }
    return;
  }

  const int from = stage.clip->isVisible() ? stage.clip->sizeHint().height() : 0;
  const int to = shown ? stage.clip->body_height() : 0;

  stage.clip->set_reveal(from);
  stage.clip->show();

  {
    // retargeting can emit a sample at the previous animation time
    const QSignalBlocker blocker(stage.reveal);
    stage.reveal->setDuration(shown ? motion::section_in : motion::section_out);
    stage.reveal->setEasingCurve(shown ? motion::enter() : motion::leave());
    stage.reveal->setStartValue(from);
    stage.reveal->setEndValue(to);
    stage.reveal->setCurrentTime(0);
  }

  stage.reveal->start();
}

void PostProcessDock::Impl::refresh_scope(PostEffect effect)
{
  const meta::AttributeContainer *p_container = this->container();
  Stage                          *p_stage = this->find(effect);

  if (p_container && p_stage)
    p_stage->row->scope->set_glyph(model_post_glyph(*p_container, effect));
}

void PostProcessDock::Impl::refresh_chain()
{
  Stage *p_first = nullptr;
  Stage *p_last = nullptr;

  for (Stage &stage : this->stages)
    if (stage.shown)
    {
      if (!p_first)
        p_first = &stage;
      p_last = &stage;
    }

  // the wire runs up from the tray through every stage and stops at the first
  for (Stage &stage : this->stages)
    stage.row->set_first(&stage == p_first);

  this->tray->set_live(p_last != nullptr);
  this->tray->refresh_hint();
}

void PostProcessDock::Impl::sync()
{
  BaseNode *p_node = this->resolver ? this->resolver() : nullptr;
  if (!p_node)
    return;

  meta::ContainerGroup &group = p_node->get_meta_group();

  if (group.current_container_name().value_or(std::string{}) != this->container_name)
  {
    this->rebuild();
    return;
  }

  const meta::AttributeContainer &container = group.current();

  for (Stage &stage : this->stages)
  {
    const bool active = is_post_effect_active(container, stage.effect);

    // Mid-drag the stage stays whatever the value passes through; see
    // end_stage_edit() for what happens when the drag ends on neutral.
    const bool held = this->editing && *this->editing == stage.effect;

    if (active != stage.shown && !held)
      this->set_shown(stage, active, /* animate */ this->q->isVisible());

    for (meta::qt::MetaWidget *widget : stage.rows)
      widget->sync_widget_from_model();

    stage.row->scope->set_glyph(model_post_glyph(container, stage.effect));
  }

  this->refresh_chain();
}

PostProcessDock::PostProcessDock(NodeResolver                resolver,
                                 const std::string          &design,
                                 const meta::qt::RowContext &row_context,
                                 bool                        as_card,
                                 QWidget                    *parent)
    : QWidget(parent), impl(std::make_unique<Impl>())
{
  Logger::log()->trace("PostProcessDock::PostProcessDock");

  this->impl->q = this;
  this->impl->resolver = std::move(resolver);
  this->impl->design = design;
  this->impl->ctx = row_context;
  this->impl->theme = row_context.theme ? row_context.theme
                                        : &meta::qt::ThemeRegistry::instance().fallback();
  this->impl->as_card = as_card;

  this->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

  // The pieces of the dock are QWidget subclasses without a meta-object of
  // their own, so to a stylesheet they are plain QWidgets, and the host's
  // background rule fills each one with the page colour: a dark slab over the
  // card. They all paint what they need themselves.
  this->setStyleSheet(".QWidget { background: transparent; }");

  auto *layout = new QVBoxLayout(this);
  layout->setSpacing(0);

  if (as_card)
  {
    // The insets a section card has, so the dock lines up with the ones above:
    // value fields end where theirs do, and the scopes sit in the column the
    // pin and the preset label start in.
    const meta::qt::Metrics &m = this->impl->theme->metrics;
    layout->setContentsMargins(m.section_card_margin + m.section_body_padding_x_narrow,
                               m.section_card_gap / 2 + 5,
                               m.section_card_margin + m.section_body_padding_x,
                               m.section_card_gap / 2 + 3);
  }
  else
  {
    layout->setContentsMargins(0, 4, 0, 4);
  }

  // stages first, the tray under them: see PostEffectTray for why it is the last row
  this->impl->stage_layout = new QVBoxLayout();
  this->impl->stage_layout->setContentsMargins(0, 0, 0, 0);
  this->impl->stage_layout->setSpacing(0);
  layout->addLayout(this->impl->stage_layout);

  this->impl->tray = new PostEffectTray(*this->impl->theme, this);
  layout->addWidget(this->impl->tray);

  this->impl->rebuild();
}

PostProcessDock::~PostProcessDock()
{
  // the range rows are drawn with a theme the dock owns, so they go first
  for (Impl::Stage &stage : this->impl->stages)
    delete stage.clip;
}

bool PostProcessDock::is_needed(BaseNode &node)
{
  for (const auto &[name, p_container] : node.get_meta_group().containers())
    if (p_container && has_post_effects(*p_container))
      return true;

  return false;
}

void PostProcessDock::sync_from_model() { this->impl->sync(); }

void PostProcessDock::paintEvent(QPaintEvent *)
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

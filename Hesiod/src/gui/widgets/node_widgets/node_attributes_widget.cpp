/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <fstream>
#include <regex>

#include <QAction>
#include <QApplication>
#include <QDesktopServices>
#include <QFileDialog>
#include <QLayout>
#include <QMenu>
#include <QStackedWidget>
#include <QStyle>
#include <QToolButton>

#include "meta/metadata/keys.hpp"
#include "meta_qt/container_group_widget.hpp"
#include "meta_qt/ui/design_registry.hpp"
#include "meta_qt/ui/theme.hpp"
#include "meta_qt/widgets/collapsible_section.hpp"
#include "meta_qt/widgets/preset_combo_box.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/project_ui.hpp"
#include "hesiod/gui/undo/change_node_attribute_command.hpp"
#include "hesiod/gui/undo/undo_manager.hpp"
#include "hesiod/gui/widgets/biomes/biome_library_widget.hpp"
#include "hesiod/gui/widgets/biomes/biome_lut_editor_widget.hpp"
#include "hesiod/gui/widgets/biomes/biome_texture_editor_widget.hpp"
#include "hesiod/gui/widgets/dialogs/documentation_popup.hpp"
#include "hesiod/gui/widgets/node_widgets/export_actions_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/node_attributes_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/properties_panel_design.hpp"
#include "hesiod/gui/widgets/node_widgets/properties_panel_header.hpp"
#include "hesiod/gui/widgets/post_process/post_process_dock.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/constants/node_preset_manager.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/legacy/legacy_converter.hpp"

namespace hesiod
{

namespace
{

/** @brief True when any attribute anywhere in the group declares a ui.category.
 *
 * A node that builds its own sections does not want a root one wrapped around
 * them. Every container is checked, not just the current one, because the root
 * category is decided once for the whole group: reading only the current
 * container meant switching to a container whose attributes are all
 * uncategorised put a second card around the sections of the others.
 */
bool has_categorised_attributes(BaseNode &node)
{
  for (const auto &[name, p_container] : node.get_meta_group().containers())
  {
    if (!p_container)
      continue;

    for (const auto &key : p_container->insertion_order())
      if (const auto *p_attr = p_container->find(key))
        if (!meta::common::category(*p_attr).empty())
          return true;
  }

  return false;
}

} // namespace

NodeAttributesWidget::NodeAttributesWidget(std::weak_ptr<GraphNode>  p_graph_node,
                                           const std::string        &node_id,
                                           QPointer<GraphNodeWidget> p_graph_node_widget,
                                           bool                      add_toolbar,
                                           QWidget                  *parent)
    : QWidget(parent), p_graph_node(p_graph_node), node_id(node_id),
      p_graph_node_widget(p_graph_node_widget), add_toolbar(add_toolbar)
{
  Logger::log()->trace("NodeAttributesWidget::NodeAttributesWidget: node {}", node_id);

  this->setAttribute(Qt::WA_DeleteOnClose);

  this->setup_layout();
}

QWidget *NodeAttributesWidget::create_toolbar()
{
  Logger::log()->trace("NodeAttributesWidget::create_toolbar");

  QWidget     *toolbar = new QWidget(this);
  QHBoxLayout *layout = new QHBoxLayout(toolbar);
  layout->setContentsMargins(0, 0, 0, 0);
  const PropertiesPanelDesign &panel = properties_panel_design();
  if (panel.has_own_chrome)
  {
    layout->setSpacing(2);
    toolbar->setObjectName("PropertiesPanelActions");
    toolbar->setStyleSheet(properties_action_style(*panel.theme));
    toolbar->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  }

  // Every entry is a QAction rather than a bare button, because the same
  // handful of them now appear in two places: three as buttons on the bar and
  // the rest as rows in the overflow menu. An action carries its own icon and
  // label, so a menu row and a button tooltip cannot drift apart, and each
  // behaviour is still connected exactly once.
  auto make_action = [&](const QIcon &icon, const QString &text)
  { return new QAction(icon, text, toolbar); };

  auto *update_act = make_action(HSD_ICON("refresh"), "Force Update");
  auto *reset_act = make_action(HSD_ICON("settings_backup_restore"), "Reset Settings");
  auto *help_act = make_action(HSD_ICON("help"), "Help");
  auto *info_act = make_action(HSD_ICON("info"), "Node Information");
  auto *bckp_act = make_action(HSD_ICON("bookmark"), "Backup State");
  auto *revert_act = make_action(HSD_ICON("u_turn_left"), "Revert State");
  auto *doc_act = make_action(HSD_ICON("link"), "Online Documentation");

  // Visible on the bar: the three that get reached while actually working on a
  // node. Nine unlabelled icons of equal weight gave no clue which of them a
  // user wants most of the time, and re-running the node is not the same kind
  // of thing as exporting a preset to disk.
  for (auto *action : {update_act, reset_act, help_act})
  {
    QToolButton *btn = new QToolButton;
    btn->setDefaultAction(action);
    layout->addWidget(btn);
  }

  // State/preset buttons operate on the Meta container json (snapshot manager
  // for state, json_to/json_from for presets).
  auto meta_container = [this]() -> meta::AttributeContainer *
  {
    auto gno = this->p_graph_node.lock();
    if (!gno)
      return nullptr;
    BaseNode *p_node = gno->get_node_ref_by_id<BaseNode>(this->node_id);
    if (!p_node)
      return nullptr;
    return &p_node->get_meta_group().current();
  };

  if (!panel.has_own_chrome)
    layout->addStretch();

  // Everything else, by name. These are the occasional ones, and a menu row
  // spelling out "Backup State" is easier to find than a bookmark glyph the
  // user has to hover to identify.
  auto *overflow_btn = new QToolButton;
  overflow_btn->setIcon(HSD_ICON("more_horiz"));
  overflow_btn->setToolTip("More Actions");
  overflow_btn->setAccessibleName("More Actions");
  overflow_btn->setPopupMode(QToolButton::InstantPopup);

  auto *overflow_menu = new QMenu(overflow_btn);
  overflow_menu->addAction(info_act);
  overflow_menu->addSeparator();
  overflow_menu->addAction(bckp_act);
  overflow_menu->addAction(revert_act);
  overflow_menu->addSeparator();
  overflow_menu->addAction(doc_act);

  if (panel.has_own_chrome)
    style_panel_menu(*overflow_menu, *panel.theme);

  overflow_btn->setMenu(overflow_menu);
  layout->addWidget(overflow_btn);
  if (panel.has_own_chrome)
    for (auto *button : toolbar->findChildren<QToolButton *>())
    {
      button->setFixedSize(28, 28);
      button->setIconSize(QSize(16, 16));
      button->setCursor(Qt::PointingHandCursor);
      if (button->defaultAction())
        button->setAccessibleName(button->defaultAction()->text());
    }

  // --- connections

  // use node id + graph_node instead of the node pointer for safety
  // (no lifetime warranty on p_node)
  this->connect(update_act,
                &QAction::triggered,
                this,
                [this]()
                {
                  auto gno = this->p_graph_node.lock();
                  if (!gno)
                    return;

                  gno->update(this->node_id);
                });

  this->connect(info_act,
                &QAction::triggered,
                this,
                [this]()
                {
                  auto gno = this->p_graph_node.lock();
                  if (!gno)
                    return;

                  if (this->p_graph_node_widget)
                    this->p_graph_node_widget->on_node_info(this->node_id);
                });

  this->connect(bckp_act,
                &QAction::triggered,
                this,
                [this, meta_container]()
                {
                  if (auto *c = meta_container())
                    c->snapshot_manager().save("user_state", c->json_to());
                });

  this->connect(revert_act,
                &QAction::triggered,
                this,
                [this, meta_container]()
                {
                  if (auto *c = meta_container())
                  {
                    if (c->snapshot_manager().has("user_state"))
                    {
                      c->json_from(c->snapshot_manager().load("user_state"), true);
                      this->sync_from_model();
                      if (auto gno = this->p_graph_node.lock())
                        gno->update(this->node_id);
                    }
                  }
                });

  this->connect(
      reset_act,
      &QAction::triggered,
      this,
      [this, meta_container]()
      {
        auto gno = this->p_graph_node.lock();
        if (!gno)
          return;
        BaseNode *p_node = gno->get_node_ref_by_id<BaseNode>(this->node_id);
        if (!p_node)
          return;

        // the initial state is the whole group's, in values only: the
        // part of the container shown goes back to it
        auto                 *c = meta_container();
        const nlohmann::json &initial = p_node->get_initial_meta_state();
        const auto            name = p_node->get_meta_group().current_container_name();
        if (!c || !name || !initial.contains("containers") ||
            !initial["containers"].contains(*name))
          return;

        c->json_from(initial["containers"][*name], meta::SerializationMode::state, true);
        this->sync_from_model();
        gno->update(this->node_id);
      });

  this->connect(help_act,
                &QAction::triggered,
                this,
                [this]()
                {
                  auto gno = this->p_graph_node.lock();
                  if (!gno)
                    return;

                  if (auto *p_node = gno->get_node_ref_by_id<BaseNode>(this->node_id))
                  {
                    auto *popup = new DocumentationPopup(
                        p_node->get_label(),
                        p_node->get_documentation_html());
                    popup->setAttribute(Qt::WA_DeleteOnClose);
                    popup->show();
                  }
                });

  this->connect(
      doc_act,
      &QAction::triggered,
      this,
      [this]()
      {
        auto gno = this->p_graph_node.lock();
        if (!gno)
          return;

        if (auto *p_node = gno->get_node_ref_by_id<BaseNode>(this->node_id))
        {
          std::string
              url = "https://hesioddoc.readthedocs.io/en/latest/node_reference/nodes/" +
                    p_node->get_label();
          QDesktopServices::openUrl(QUrl(url.c_str()));
        }
      });

  return toolbar;
}

void NodeAttributesWidget::sync_from_model()
{
  // This slot is delivered through a queued connection (see setup_layout), so it
  // can arrive after the node it mirrors has already been removed from the
  // graph. Meta's sync callbacks capture raw pointers and references into the
  // node's attribute container, so syncing against a dead node dereferences
  // freed memory. Drop the stale event instead.
  auto gno = this->p_graph_node.lock();
  if (!gno)
    return;

  BaseNode *p_node = gno->get_node_ref_by_id<BaseNode>(this->node_id);
  if (!p_node)
    return;

  if (dynamic_cast<meta::qt::ContainerGroupWidget *>(this->meta_widget))
  {
    const std::string model_container = p_node->get_meta_group()
                                            .current_container_name()
                                            .value_or(std::string{});

    if (!model_container.empty())
    {
      this->is_switching_container_programmatically = true;
      this->current_container_name = model_container;
    }
  }

  if (this->meta_widget)
    this->meta_widget->on_sync_widget_from_model();

  // after the container switch above, so the chain is rebuilt for the right one
  if (this->post_dock)
    this->post_dock->sync_from_model();

  if (this->export_actions)
    this->export_actions->sync_from_model();

  if (this->biome_lut_editor)
    this->biome_lut_editor->sync_from_model();

  if (this->biome_texture_editor)
    this->biome_texture_editor->sync_from_model();

  this->is_switching_container_programmatically = false;
}

bool NodeAttributesWidget::is_meta_backed() const { return this->meta_widget != nullptr; }

PostProcessDock *NodeAttributesWidget::release_post_dock()
{
  if (!this->post_dock)
    return nullptr;

  if (this->layout())
    this->layout()->removeWidget(this->post_dock);

  this->post_dock->setParent(nullptr);
  return this->post_dock;
}

void NodeAttributesWidget::setup_layout()
{
  Logger::log()->trace("NodeAttributesWidget::setup_layout");

  auto gno = this->p_graph_node.lock();
  if (!gno)
    return;

  BaseNode *p_node = gno->get_node_ref_by_id<BaseNode>(this->node_id);
  if (!p_node)
    return;

  // --- main layout (built once)
  QVBoxLayout *main_layout = new QVBoxLayout(this);
  main_layout->setAlignment(Qt::AlignTop);
  main_layout->setSpacing(4);
  main_layout->setContentsMargins(0, 0, 0, 0);

  if (this->add_toolbar)
    main_layout->addWidget(this->create_toolbar());

  const PropertiesPanelDesign &panel = properties_panel_design();

  // --- Preset combo box backed by Meta SnapshotManager
  std::string node_type = p_node->get_node_type();
  if (!node_type.empty())
  {
    auto &sm = NodePresetManager::get_instance().get_snapshot_manager(node_type);
    auto *preset_combo = new meta::qt::PresetComboBox(&sm, this);

    if (panel.has_own_chrome && panel.theme)
      preset_combo->set_theme(*panel.theme);

    preset_combo->set_snapshot_provider(
        [this]() -> nlohmann::json
        {
          if (auto gno = this->p_graph_node.lock())
            if (BaseNode *p_node = gno->get_node_ref_by_id<BaseNode>(this->node_id))
              return p_node->get_meta_group().json_to(meta::SerializationMode::state);

          return nlohmann::json::object();
        });

    this->connect(
        preset_combo,
        &meta::qt::PresetComboBox::preset_selected,
        this,
        [this](const std::string &name, const nlohmann::json &snapshot)
        {
          if (auto gno = this->p_graph_node.lock())
          {
            if (BaseNode *p_node = gno->get_node_ref_by_id<BaseNode>(this->node_id))
            {
              auto          &group = p_node->get_meta_group();
              nlohmann::json old_state = group.json_to(meta::SerializationMode::state);
              nlohmann::json group_json = convert_legacy_container_group_json(group,
                                                                              snapshot);

              if (old_state != group_json)
              {
                const std::string label = "Apply Preset " + name + " to " + this->node_id;
                if (QUndoStack *stack = UndoManager::instance().get_stack())
                {
                  stack->push(new ChangeNodeGroupStateCommand(this->p_graph_node,
                                                              this->node_id,
                                                              label,
                                                              old_state,
                                                              group_json));
                }
                else
                {
                  group.json_from(group_json, meta::SerializationMode::state, true);
                  p_node->post_update_event.notify(*p_node);
                  gno->update(this->node_id);
                }
              }
            }
          }
        });

    this->connect(
        preset_combo,
        &meta::qt::PresetComboBox::preset_saved,
        this,
        [node_type](const std::string &name)
        { NodePresetManager::get_instance().save_user_preset(node_type, name); });

    this->connect(
        preset_combo,
        &meta::qt::PresetComboBox::preset_deleted,
        this,
        [node_type](const std::string &name)
        { NodePresetManager::get_instance().delete_user_preset(node_type, name); });

    main_layout->addWidget(preset_combo);
  }

  // --- position pickers (XY canvases) take the shape of the domain: a 2:1
  // graph gets a 2:1 plane, so a point sits where it will in the terrain

  if (const GraphConfig *config = gno->get_config_ref())
    if (config->shape.x > 0 && config->shape.y > 0)
    {
      const float aspect = float(config->shape.x) / float(config->shape.y);
      for (auto &[name, container] : p_node->get_meta_group().containers())
        for (auto &[key, attr] : *container)
        {
          auto              &md = attr->metadata();
          const std::string *type = md.try_value<std::string>(
              meta::keys::ui::widget_type);
          if (!type || *type != "XYCanvas")
            continue;
          if (float *value = md.try_value<float>(meta::keys::ui::plane_aspect))
            *value = aspect;
          else
            md.add(std::string(meta::keys::ui::plane_aspect), aspect);
        }
    }

  // --- Meta ContainerGroupWidget

  // Registers the designs on first call and validates the configured name.

  meta::qt::RowContext row_ctx;
  row_ctx.theme = panel.theme;

  // Only `this` is captured. The defaults live on the node, so reading them
  // through the live node keeps the lookup correct after the node switches
  // container: capturing the container name at build time meant a CoherentNoise
  // switched to Ridged still resolved its defaults against the fbm container,
  // and nothing ever showed as modified. It also avoids copying the whole
  // initial state into the closure, which on a Brush node is a heightmap.
  row_ctx.default_value = [this](const std::string &key) -> std::any
  {
    auto gno = this->p_graph_node.lock();
    if (!gno)
      return {};

    BaseNode *p_current = gno->get_node_ref_by_id<BaseNode>(this->node_id);
    if (!p_current)
      return {};

    const std::string container_name = p_current->get_meta_group()
                                           .current_container_name()
                                           .value_or(std::string{});

    return p_current->get_initial_default(container_name, key);
  };

  auto options = meta::qt::ContainerRenderOptions{
      .design = panel.design,
      .row_context = row_ctx,
      .category_policy = meta::qt::CategoryPolicy::Merged,
      // Uncategorised attributes would otherwise sit bare under the toolbar
      // with no card behind them, which on a node with a single parameter looks
      // like an unfinished panel rather than a small one.
      //
      // Only when the node has no categories of its own, though: adding a root
      // section to a node that already has some wraps every real section in a
      // second card, which reads as nested boxes rather than grouping.
      .root_category_name = (panel.has_own_chrome && !has_categorised_attributes(*p_node))
                                ? std::string{"Parameters"}
                                : std::string{},
      .collapse_regex = std::regex(
          "Post-Process.*|Default Noise|Default Mask Definition|Mask "
          "Preprocessing|Advanced|Stretching|FBM Layers|Solver Options")};

  // The shared post-processing attributes are not rows in the list: they are
  // the output chain after the sections, see PostProcessDock. Declining
  // them here keeps them out of the sections without touching their metadata,
  // which the node documentation still reads the category from.
  const bool has_output_chain = PostProcessDock::is_needed(*p_node);
  const bool has_biome_lut = BiomeLutEditorWidget::is_needed(*p_node);
  const bool has_biome_tex = BiomeTextureEditorWidget::is_needed(*p_node);

  if (has_output_chain || has_biome_lut || has_biome_tex)
    options.row_renderer =
        [design = panel.design, row_ctx, has_output_chain, has_biome_lut, has_biome_tex](
            meta::AbstractAttribute *p_attr) -> meta::qt::MetaWidget *
    {
      if (!p_attr)
        return nullptr;

      if (has_output_chain && is_post_effect_attribute(p_attr->name()))
        return nullptr;

      if (has_biome_lut && BiomeLutEditorWidget::is_hidden_attribute(p_attr->name()))
        return nullptr;

      if (has_biome_tex && BiomeTextureEditorWidget::is_hidden_attribute(p_attr->name()))
        return nullptr;

      return meta::qt::render_row(p_attr, design, row_ctx);
    };

  this->meta_widget = meta::qt::render(p_node->get_meta_group(),
                                       options,
                                       this,
                                       /* render_single_group_as_a_container */ true);

  if (this->meta_widget && this->meta_widget->layout())
    this->meta_widget->layout()->setAlignment(Qt::AlignTop);

  // ...which leaves the section they were alone in with nothing to show. A
  // node's own attributes filed under the same name keep theirs.
  if (has_output_chain || has_biome_lut)
    for (auto *section :
         this->meta_widget->findChildren<meta::qt::CollapsibleSection *>())
      if (section->content_layout && section->content_layout->count() == 0)
        section->hide();

  for (auto *stacked : this->meta_widget->findChildren<QStackedWidget *>())
  {
    for (int i = 0; i < stacked->count(); ++i)
    {
      if (auto *page = stacked->widget(i))
      {
        if (page->layout())
          page->layout()->setAlignment(Qt::AlignTop);
      }
    }

    // A stack is as tall as its tallest page. That goes unnoticed while the
    // stack is the last thing in the panel, and leaves a hole above the output
    // chain now that something follows it. Only the page on show gets a say.
    if (has_output_chain)
    {
      const auto fit_to_current_page = [stacked]()
      {
        for (int i = 0; i < stacked->count(); ++i)
          if (auto *page = stacked->widget(i))
            page->setSizePolicy(page->sizePolicy().horizontalPolicy(),
                                i == stacked->currentIndex() ? QSizePolicy::Preferred
                                                             : QSizePolicy::Ignored);
        stacked->updateGeometry();
      };

      fit_to_current_page();
      this->connect(stacked, &QStackedWidget::currentChanged, this, fit_to_current_page);
    }
  }

  for (auto *section : this->meta_widget->findChildren<meta::qt::CollapsibleSection *>())
  {
    this->connect(section,
                  &meta::qt::CollapsibleSection::expanded_state_changed,
                  this,
                  [this]()
                  {
                    this->updateGeometry();
                    if (auto *p = this->parentWidget())
                      p->updateGeometry();
                  });
  }

  // Push undo commands on user edits
  auto get_container_info = [this]() -> std::pair<std::string, meta::AttributeContainer *>
  {
    auto gno = this->p_graph_node.lock();
    if (!gno)
      return {"", nullptr};

    BaseNode *p_current = gno->get_node_ref_by_id<BaseNode>(this->node_id);
    if (!p_current)
      return {"", nullptr};

    const std::string name = p_current->get_meta_group()
                                 .current_container_name()
                                 .value_or(std::string{});
    return {name, &p_current->get_meta_group().current()};
  };

  // Named so that everything in this widget that edits the node records its
  // edits for undo and triggers the recompute in the same way.
  const auto on_edit_started = [this, get_container_info]()
  {
    auto [name, container] = get_container_info();
    if (container)
    {
      this->state_before_edit = container->json_to(meta::SerializationMode::state);
      this->is_in_edit = true;
    }
  };

  const auto on_edit_ended = [this, get_container_info]()
  {
    auto [name, container] = get_container_info();
    if (container && this->is_in_edit)
    {
      nlohmann::json new_state = container->json_to(meta::SerializationMode::state);
      if (new_state != this->state_before_edit)
      {
        if (QUndoStack *stack = UndoManager::instance().get_stack())
        {
          stack->push(new ChangeNodeAttributeCommand(this->p_graph_node,
                                                     this->node_id,
                                                     name,
                                                     this->state_before_edit,
                                                     new_state));
        }
      }
    }
    this->is_in_edit = false;
  };

  const auto recompute = [this]()
  {
    auto gno = this->p_graph_node.lock();
    if (!gno)
      return;
    if (auto *p_node = gno->get_node_ref_by_id<BaseNode>(this->node_id))
      p_node->on_settings_changed();
    gno->update(this->node_id);
  };

  // Recompute on value_changed or edit_ended depending on app settings.
  const bool live_update = HSD_CTX.app_settings.node_editor.live_update;

  this->connect(this->meta_widget,
                &meta::qt::MetaWidget::edit_started,
                this,
                on_edit_started);

  this->connect(this->meta_widget,
                &meta::qt::MetaWidget::edit_ended,
                this,
                on_edit_ended);

  this->connect(this->meta_widget,
                live_update ? &meta::qt::MetaWidget::value_changed
                            : &meta::qt::MetaWidget::edit_ended,
                this,
                recompute);

  // --- output chain

  if (has_output_chain)
  {
    // by value rather than through `this`, so the chain finds its node on its
    // own wherever it ends up in the panel
    this->post_dock = new PostProcessDock(
        [graph = this->p_graph_node, id = this->node_id]() -> BaseNode *
        {
          auto gno = graph.lock();
          return gno ? gno->get_node_ref_by_id<BaseNode>(id) : nullptr;
        },
        panel.design,
        row_ctx,
        panel.has_own_chrome,
        this);

    this->connect(this->post_dock, &PostProcessDock::edit_started, this, on_edit_started);

    this->connect(this->post_dock, &PostProcessDock::edit_ended, this, on_edit_ended);

    this->connect(this->post_dock,
                  live_update ? &PostProcessDock::value_changed
                              : &PostProcessDock::edit_ended,
                  this,
                  recompute);
  }

  // --- biome LUT editor (BiomeMap nodes)

  if (has_biome_lut)
  {
    this->biome_lut_editor = new BiomeLutEditorWidget(
        [graph = this->p_graph_node, id = this->node_id]() -> BaseNode *
        {
          auto gno = graph.lock();
          return gno ? gno->get_node_ref_by_id<BaseNode>(id) : nullptr;
        },
        this);

    this->connect(this->biome_lut_editor,
                  &BiomeLutEditorWidget::edit_started,
                  this,
                  on_edit_started);

    this->connect(this->biome_lut_editor,
                  &BiomeLutEditorWidget::edit_ended,
                  this,
                  on_edit_ended);

    this->connect(this->biome_lut_editor,
                  live_update ? &BiomeLutEditorWidget::value_changed
                              : &BiomeLutEditorWidget::edit_ended,
                  this,
                  recompute);

    this->connect(this->meta_widget,
                  &meta::qt::MetaWidget::value_changed,
                  this->biome_lut_editor,
                  &BiomeLutEditorWidget::sync_from_model);

    this->connect(this->biome_lut_editor,
                  &BiomeLutEditorWidget::open_library_requested,
                  this,
                  []()
                  {
                    if (auto *ui = HSD_APP->get_project_ui_ref())
                      if (auto *lib = ui->get_biome_library_widget_ref())
                      {
                        lib->show();
                        lib->raise();
                        lib->activateWindow();
                      }
                  });
  }

  // --- biome texture editor (BiomeTexture nodes)

  if (has_biome_tex)
  {
    this->biome_texture_editor = new BiomeTextureEditorWidget(
        [graph = this->p_graph_node, id = this->node_id]() -> BaseNode *
        {
          auto gno = graph.lock();
          return gno ? gno->get_node_ref_by_id<BaseNode>(id) : nullptr;
        },
        this);

    this->connect(this->biome_texture_editor,
                  &BiomeTextureEditorWidget::edit_started,
                  this,
                  on_edit_started);

    this->connect(this->biome_texture_editor,
                  &BiomeTextureEditorWidget::edit_ended,
                  this,
                  on_edit_ended);

    this->connect(this->biome_texture_editor,
                  live_update ? &BiomeTextureEditorWidget::value_changed
                              : &BiomeTextureEditorWidget::edit_ended,
                  this,
                  recompute);

    this->connect(this->meta_widget,
                  &meta::qt::MetaWidget::value_changed,
                  this->biome_texture_editor,
                  &BiomeTextureEditorWidget::sync_from_model);
  }

  // --- export nodes: the export itself, where it goes and its resolution

  if (ExportActionsWidget::is_needed(*p_node))
  {
    this->export_actions = new ExportActionsWidget(
        [graph = this->p_graph_node, id = this->node_id]() -> BaseNode *
        {
          auto gno = graph.lock();
          return gno ? gno->get_node_ref_by_id<BaseNode>(id) : nullptr;
        },
        panel.design,
        row_ctx,
        panel.has_own_chrome,
        this);

    // the folder follows the file name while it is edited, the graph only
    // updates (and syncs the panel) afterwards
    this->connect(this->meta_widget,
                  &meta::qt::MetaWidget::value_changed,
                  this->export_actions,
                  &ExportActionsWidget::sync_from_model);

    this->connect(this->export_actions,
                  &ExportActionsWidget::resolution_picked,
                  this,
                  [this](const glm::ivec2 &shape)
                  {
                    auto gno = this->p_graph_node.lock();
                    if (!gno || !gno->get_config_ref() || !this->p_graph_node_widget)
                      return;

                    GraphConfig config = *gno->get_config_ref();
                    config.set_shape(shape);

                    // the graph rebuild can replace this panel: leave the
                    // slot before it runs
                    QMetaObject::invokeMethod(
                        this->p_graph_node_widget,
                        [gnw = this->p_graph_node_widget, config]()
                        { gnw->apply_new_config(config); },
                        Qt::QueuedConnection);
                  });

    this->connect(this->export_actions,
                  &ExportActionsWidget::bake_requested,
                  HSD_APP,
                  &HesiodApplication::on_export_batch,
                  Qt::QueuedConnection);

    if (this->p_graph_node_widget)
      this->connect(this->p_graph_node_widget,
                    &GraphNodeWidget::config_changed,
                    this->export_actions,
                    &ExportActionsWidget::sync_from_model);
  }

  if (auto *group_widget = dynamic_cast<meta::qt::ContainerGroupWidget *>(
          this->meta_widget))
  {
    this->current_container_name = p_node->get_meta_group()
                                       .current_container_name()
                                       .value_or(std::string{});

    group_widget->setStyleSheet("QTabBar::tab {"
                                "  min-height: 20px;"
                                "  padding: 4px 8px;"
                                "  border-top-left-radius: 4px;"
                                "  border-top-right-radius: 4px;"
                                "  border-bottom-left-radius: 0px;"
                                "  border-bottom-right-radius: 0px;"
                                "}"
                                "QTabBar::tab:selected {"
                                "  margin-bottom: -1px;"
                                "}");

    this->connect(group_widget,
                  &meta::qt::ContainerGroupWidget::current_container_changed,
                  this,
                  [this](const std::string &new_container)
                  {
                    if (this->is_switching_container_programmatically)
                      return;

                    auto gno = this->p_graph_node.lock();
                    if (!gno)
                      return;

                    const std::string old_container = this->current_container_name;
                    this->current_container_name = new_container;

                    // each container has its own chain
                    if (this->post_dock)
                      this->post_dock->sync_from_model();

                    if (old_container != new_container && !old_container.empty())
                    {
                      if (QUndoStack *stack = UndoManager::instance().get_stack())
                      {
                        stack->push(new ChangeNodeAttributeCommand(this->p_graph_node,
                                                                   this->node_id,
                                                                   old_container,
                                                                   new_container,
                                                                   nlohmann::json{},
                                                                   nlohmann::json{}));
                      }
                    }

                    gno->update(this->node_id);
                  });
  }

  this->post_update_conn = p_node->post_update_event.subscribe(
      [this](gnode::Node &)
      { QMetaObject::invokeMethod(this, "sync_from_model", Qt::QueuedConnection); });

  if (this->export_actions)
    main_layout->addWidget(this->export_actions);

  if (this->biome_lut_editor)
    main_layout->addWidget(this->biome_lut_editor);

  if (this->biome_texture_editor)
    main_layout->addWidget(this->biome_texture_editor);

  main_layout->addWidget(this->meta_widget);

  if (this->post_dock)
    main_layout->addWidget(this->post_dock);
}

} // namespace hesiod

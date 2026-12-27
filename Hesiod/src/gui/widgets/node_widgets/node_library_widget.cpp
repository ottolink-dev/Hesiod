/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <functional>
#include <utility>

#include <QHeaderView>
#include <QPushButton>
#include <QToolTip>

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/node_widgets/node_library_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette/category_glyph.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette/node_palette_style.hpp"
#include "hesiod/gui/widgets/shell/menu_chrome.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/node_factory.hpp"
#include "hesiod/model/utils.hpp"

#define HSD_CAT_BASE_ALPHA 0.5f
#define HSD_CAT_DIM_ALPHA 0.3f

namespace hesiod
{

namespace
{

constexpr int kHintRole = Qt::UserRole + 1;

std::set<NodeLibraryWidget *> &live_libraries()
{
  static std::set<NodeLibraryWidget *> instances;
  return instances;
}

} // namespace

QColor helper_dim_color(const QColor &color, const QColor &bg, float amount)
{
  amount = std::clamp(amount, 0.f, 1.f);

  return QColor(color.red() * amount + bg.red() * (1.f - amount),
                color.green() * amount + bg.green() * (1.f - amount),
                color.blue() * amount + bg.blue() * (1.f - amount),
                color.alpha());
}

NodeLibraryWidget::NodeLibraryWidget(QWidget *parent) : QWidget(parent)
{
  Logger::log()->trace("NodeLibraryWidget::NodeLibraryWidget");

  live_libraries().insert(this);

  this->search_bar = new QLineEdit(this);
  this->tree_widget = new LibraryTreeWidget(this);

  this->setMinimumWidth(256);
  this->setup_layout();
  this->setup_connections();

  this->setToolTip("Double Click: New node\nRight Click: Add or remove from "
                   "Favorites\nCtrl + Double Click: Replace selected "
                   "node\nShift + Double Click: Chain to selected node");
}

NodeLibraryWidget::~NodeLibraryWidget() { live_libraries().erase(this); }

void NodeLibraryWidget::json_from(nlohmann::json const &json)
{
  Logger::log()->trace("NodeLibraryWidget::json_from");

  std::function<void(QTreeWidgetItem *, const nlohmann::json &)> apply =
      [&](QTreeWidgetItem *item, const nlohmann::json &obj)
  {
    std::string key = item->text(0).toStdString();
    if (!obj.contains(key))
      return;

    const nlohmann::json &entry = obj.at(key);
    item->setExpanded(entry.value("expanded", true));

    if (entry.contains("children"))
      for (int i = 0; i < item->childCount(); ++i)
        apply(item->child(i), entry.at("children"));
  };

  for (int i = 0; i < this->tree_widget->topLevelItemCount(); ++i)
    apply(this->tree_widget->topLevelItem(i), json);
}

nlohmann::json NodeLibraryWidget::json_to() const
{
  Logger::log()->trace("NodeLibraryWidget::json_to");

  nlohmann::json json;

  std::function<void(QTreeWidgetItem *, nlohmann::json &)> collect =
      [&](QTreeWidgetItem *item, nlohmann::json &obj)
  {
    const bool is_leaf = !item->data(0, Qt::UserRole).toString().isEmpty();
    const bool is_hint = item->data(0, kHintRole).toBool();
    if (is_leaf || is_hint)
      return;

    nlohmann::json entry;
    entry["expanded"] = item->isExpanded();
    entry["children"] = nlohmann::json::object();

    for (int i = 0; i < item->childCount(); ++i)
      collect(item->child(i), entry["children"]);

    obj[item->text(0).toStdString()] = entry;
  };

  for (int i = 0; i < this->tree_widget->topLevelItemCount(); ++i)
    collect(this->tree_widget->topLevelItem(i), json);

  return json;
}

void NodeLibraryWidget::rebuild_favorites_section()
{
  if (!this->favorite_root)
    return;

  // clear old children
  while (this->favorite_root->childCount() > 0)
    delete this->favorite_root->takeChild(0);

  const auto  &color_map = HSD_CTX.node_graph_palette.category_color_map;
  const QColor base = HSD_CTX.app_settings.colors.bg_primary;
  const QColor fav_color = favorite_category_color();
  const QIcon  star_icon = favorite_star_icon(fav_color, true, 14);

  // update star indicators on original category items (only touch changed rows)
  for (const auto &[node_type, item] : this->original_leaf_items)
  {
    if (!item)
      continue;

    const bool is_fav = this->favorites.contains(node_type);
    if (is_fav != !item->icon(0).isNull())
      item->setIcon(0, is_fav ? star_icon : QIcon());
  }

  // populate Favorite category in sorted order, keeping only valid inventory nodes
  bool any_favorite = false;
  for (const std::string &node_type : this->favorites)
  {
    const auto inv_it = this->inventory.find(node_type);
    if (inv_it == this->inventory.end())
      continue;

    any_favorite = true;

    QColor                         cat_color = fav_color;
    const std::vector<std::string> categories = split_string(inv_it->second, '/');
    if (!categories.empty())
    {
      const auto color_it = color_map.find(categories.front());
      if (color_it != color_map.end())
        cat_color = color_it->second;
    }
    cat_color.setAlphaF(HSD_CAT_BASE_ALPHA);

    auto *node_item = new QTreeWidgetItem(this->favorite_root);
    node_item->setText(0, QString::fromStdString(node_type));
    node_item->setIcon(0, star_icon);
    node_item->setBackground(
        0,
        QBrush(helper_dim_color(cat_color, base, HSD_CAT_DIM_ALPHA)));
    node_item->setData(0, Qt::UserRole, QString::fromStdString(node_type));
    node_item->setFlags(node_item->flags() | Qt::ItemIsSelectable);
  }

  if (!any_favorite)
  {
    auto *hint_item = new QTreeWidgetItem(this->favorite_root);
    hint_item->setText(0, "Right-click a node to add");
    hint_item->setData(0, kHintRole, true);
    hint_item->setFlags(Qt::NoItemFlags);
    QFont font = hint_item->font(0);
    font.setItalic(true);
    hint_item->setFont(0, font);
  }

  if (this->search_bar)
    this->filter_nodes(this->search_bar->text());
}

void NodeLibraryWidget::set_all_favorites(const std::vector<std::string> &new_favorites)
{
  for (NodeLibraryWidget *library : live_libraries())
    library->set_favorites(new_favorites);
}

void NodeLibraryWidget::set_favorites(const std::vector<std::string> &new_favorites)
{
  std::set<std::string> next;
  for (const std::string &node_type : new_favorites)
    if (!node_type.empty())
      next.insert(node_type);

  if (next == this->favorites)
    return;

  this->favorites = std::move(next);
  this->rebuild_favorites_section();
}

void NodeLibraryWidget::setup_connections()
{
  Logger::log()->trace("NodeLibraryWidget::setup_connections");

  // emit signal when the user clicks a leaf node (actual node type, not a category)
  this->connect(this->tree_widget,
                &QTreeWidget::itemDoubleClicked,
                this,
                [this](QTreeWidgetItem *item, int /*column*/)
                {
                  if (!item || item->childCount() > 0)
                    return;

                  std::string data = item->data(0, Qt::UserRole).toString().toStdString();
                  if (data.empty())
                    return;

                  if (QApplication::keyboardModifiers() & Qt::ControlModifier)
                    Q_EMIT this->node_type_selected_ctrl(data);
                  else if (QApplication::keyboardModifiers() & Qt::ShiftModifier)
                    Q_EMIT this->node_type_selected_shift(data);
                  else
                    Q_EMIT this->node_type_selected(data);
                });

  this->tree_widget->setContextMenuPolicy(Qt::CustomContextMenu);
  this->connect(this->tree_widget,
                &QWidget::customContextMenuRequested,
                this,
                &NodeLibraryWidget::show_item_context_menu);

  // filter tree as the user types
  this->connect(this->search_bar,
                &QLineEdit::textChanged,
                this,
                &NodeLibraryWidget::filter_nodes);

  this->connect(this->tree_widget,
                &LibraryTreeWidget::node_type_dragged,
                this,
                &NodeLibraryWidget::node_type_dragged);
}

void NodeLibraryWidget::setup_layout()
{
  Logger::log()->trace("NodeLibraryWidget::setup_layout");

  // --- Search bar

  this->search_bar->setPlaceholderText("Search nodes...");
  this->search_bar->setClearButtonEnabled(true);

  // --- Tree

  this->tree_widget->setHeaderHidden(true);
  this->tree_widget->setIndentation(12);
  this->tree_widget->setAnimated(HSD_CTX.app_settings.interface.enable_ui_animations);
  this->tree_widget->setSelectionMode(QAbstractItemView::NoSelection);
  this->tree_widget->header()->setStretchLastSection(true);
  this->tree_widget->header()->setSectionResizeMode(0, QHeaderView::Stretch);

  // retrieve the category -> color map from the node graph palette
  const auto  &color_map = HSD_CTX.node_graph_palette.category_color_map;
  const QColor base = HSD_CTX.app_settings.colors.bg_primary;

  // --- Favorite category first, independent of inventory categorization

  this->inventory = get_node_inventory();
  this->favorites.clear();
  for (const std::string &node_type : HSD_CTX.app_settings.node_editor.favorite_nodes)
    if (!node_type.empty())
      this->favorites.insert(node_type);

  {
    QColor fav_color = favorite_category_color();
    this->favorite_root = new QTreeWidgetItem(this->tree_widget);
    this->favorite_root->setText(0, QString::fromLatin1(node_palette::favorite_category));
    this->favorite_root->setIcon(0, favorite_star_icon(fav_color, true, 14));
    this->favorite_root->setFlags(this->favorite_root->flags() & ~Qt::ItemIsSelectable);
    fav_color.setAlphaF(HSD_CAT_BASE_ALPHA);
    this->favorite_root->setBackground(0, QBrush(fav_color));
    this->favorite_root->setExpanded(true);
  }

  // build a nested map:  category_path -> [ node_types ]
  // e.g. "Math/Arithmetic" -> ["Add", "Subtract"]
  std::map<std::string, std::vector<std::string>> category_nodes;

  for (const auto &[node_type, categories_str] : this->inventory)
  {
    // use the full slash-joined path as the category key
    category_nodes[categories_str].push_back(node_type);
  }

  // keep track of QTreeWidgetItems per path so we can build the hierarchy
  std::map<std::string, QTreeWidgetItem *> path_to_item;

  auto get_or_create_category = [&](const std::string              &categories_str,
                                    const std::vector<std::string> &categories)
      -> std::pair<QTreeWidgetItem *, QColor>
  {
    // apply category color if available (use the main category for
    // the color)
    QColor color = Qt::white;
    {
      auto color_it = color_map.find(categories.front());
      if (color_it != color_map.end())
        color = color_it->second;
    }
    color.setAlphaF(HSD_CAT_BASE_ALPHA);

    if (path_to_item.count(categories_str))
      return {path_to_item.at(categories_str), color};

    QTreeWidgetItem *parent_item = nullptr;
    std::string      current_path;

    // generate category tree
    for (size_t i = 0; i < categories.size(); ++i)
    {
      if (i > 0)
        current_path += "/";
      current_path += categories[i];

      if (!path_to_item.count(current_path))
      {
        QTreeWidgetItem *cat_item = parent_item ? new QTreeWidgetItem(parent_item)
                                                : new QTreeWidgetItem(this->tree_widget);

        cat_item->setText(0, QString::fromStdString(categories[i]));
        cat_item->setFlags(cat_item->flags() & ~Qt::ItemIsSelectable);

        // tinted background
        QColor bg = i == 0 ? color : helper_dim_color(color, base, HSD_CAT_DIM_ALPHA);
        cat_item->setBackground(0, QBrush(bg));
        cat_item->setExpanded(true);

        path_to_item[current_path] = cat_item;
      }

      parent_item = path_to_item.at(current_path);
    }

    return {parent_item, color};
  };

  for (const auto &[categories_str, node_types] : category_nodes)
  {
    std::vector<std::string> categories = split_string(categories_str, '/');

    auto [cat_item, color] = get_or_create_category(categories_str, categories);

    for (const std::string &node_type : node_types)
    {
      QTreeWidgetItem *node_item = new QTreeWidgetItem(cat_item);
      node_item->setText(0, QString::fromStdString(node_type));

      // tinted background
      QColor bg = helper_dim_color(color, base, HSD_CAT_DIM_ALPHA);
      node_item->setBackground(0, QBrush(bg));

      // store the canonical type id for retrieval in the signal
      node_item->setData(0, Qt::UserRole, QString::fromStdString(node_type));
      node_item->setFlags(node_item->flags() | Qt::ItemIsSelectable);

      this->original_leaf_items[node_type] = node_item;
    }
  }

  this->rebuild_favorites_section();

  // --- Fold / Expand buttons

  QPushButton *btn_expand = new QPushButton("Expand all", this);
  QPushButton *btn_fold = new QPushButton("Fold all", this);

  btn_expand->setFlat(true);
  btn_fold->setFlat(true);

  this->connect(btn_expand,
                &QPushButton::clicked,
                this->tree_widget,
                &QTreeWidget::expandAll);
  this->connect(btn_fold,
                &QPushButton::clicked,
                this->tree_widget,
                &QTreeWidget::collapseAll);

  QHBoxLayout *btn_layout = new QHBoxLayout();
  btn_layout->setContentsMargins(0, 0, 0, 0);
  btn_layout->setSpacing(4);
  btn_layout->addWidget(btn_expand);
  btn_layout->addWidget(btn_fold);

  // --- Assemble layout

  QVBoxLayout *layout = new QVBoxLayout(this);
  layout->setContentsMargins(4, 4, 4, 4);
  layout->setSpacing(4);
  layout->addWidget(this->search_bar);
  layout->addWidget(this->tree_widget);
  layout->addLayout(btn_layout);
  setLayout(layout);
}

void NodeLibraryWidget::show_item_context_menu(const QPoint &pos)
{
  QTreeWidgetItem *item = this->tree_widget->itemAt(pos);
  if (!item || item->childCount() > 0)
    return;

  const std::string node_type = item->data(0, Qt::UserRole).toString().toStdString();
  if (node_type.empty())
    return;

  const bool   is_fav = this->favorites.contains(node_type);
  const QColor fav_color = favorite_category_color();

  HsdMenu menu(QString::fromStdString(node_type), this);
  menu.add_header(QString::fromStdString(node_type));
  menu.addSeparator();
  QAction *toggle = menu.addAction(favorite_star_icon(fav_color, !is_fav, 16),
                                   is_fav ? "Remove from Favorites" : "Add to Favorites");

  QPointer<NodeLibraryWidget> guard(this);
  QAction *chosen = menu.exec(this->tree_widget->viewport()->mapToGlobal(pos));
  if (!guard || chosen != toggle)
    return;

  toggle_favorite_node(node_type);
}

void NodeLibraryWidget::filter_nodes(const QString &text)
{
  // Walk every item; hide category rows that have no visible children
  std::function<bool(QTreeWidgetItem *)> set_visibility =
      [&](QTreeWidgetItem *item) -> bool
  {
    if (item->data(0, kHintRole).toBool())
    {
      const bool show = text.isEmpty();
      item->setHidden(!show);
      return show;
    }

    const bool is_leaf = !item->data(0, Qt::UserRole).toString().isEmpty();
    if (is_leaf)
    {
      // leaf: show if name matches (case-insensitive)
      const bool match = text.isEmpty() ||
                         item->text(0).contains(text, Qt::CaseInsensitive);
      item->setHidden(!match);
      return match;
    }

    bool any_visible = false;
    for (int i = 0; i < item->childCount(); ++i)
      any_visible |= set_visibility(item->child(i));

    item->setHidden(!any_visible);
    if (!text.isEmpty() && any_visible)
      item->setExpanded(true);
    return any_visible;
  };

  for (int i = 0; i < this->tree_widget->topLevelItemCount(); ++i)
    set_visibility(this->tree_widget->topLevelItem(i));
}

} // namespace hesiod

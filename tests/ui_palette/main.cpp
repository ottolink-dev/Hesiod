/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <set>

#include <QAbstractItemView>
#include <QApplication>
#include <QCompleter>
#include <QDir>
#include <QEnterEvent>
#include <QMenu>
#include <QPainter>
#include <QPaintEvent>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <QCheckBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QGridLayout>
#include <QPushButton>

#include "hesiod/app/app_settings.hpp"
#include "hesiod/app/ui_scale.hpp"
#include "hesiod/gui/widgets/controls/control_tones.hpp"
#include "hesiod/gui/widgets/dialogs/scrollable_dialog.hpp"
#include "hesiod/gui/widgets/dialogs/start_screen/brand_mark.hpp"
#include "hesiod/gui/widgets/node_widgets/node_icons.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette/category_glyph.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette/palette_flyout_card.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette/palette_tree_node.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette_sidebar.hpp"
#include "hesiod/gui/widgets/shell/focus_navigator.hpp"
#include "hesiod/gui/widgets/utils/fractional_repaint_filter.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"
#include "hesiod/gui/widgets/viewers/viewport/sun_dome.hpp"
#include "hesiod/gui/widgets/viewers/viewport/viewport_style.hpp"
#include "hesiod/model/nodes/node_factory.hpp"

using namespace hesiod;

// --- tiny harness, same shape as the gnodegui node_style test

namespace
{
int g_failures = 0;

void check(bool condition, const std::string &what)
{
  if (condition)
  {
    std::cout << "  ok   " << what << "\n";
  }
  else
  {
    std::cout << "  FAIL " << what << "\n";
    ++g_failures;
  }
}

void section(const std::string &name) { std::cout << "\n[" << name << "]\n"; }

/// A stand-in inventory shaped exactly like get_node_inventory(): node type ->
/// slash-separated category path, with a deep path, a category-root node and a
/// category that the colour map does not name.
std::map<std::string, std::string> sample_inventory()
{
  return {
      {"Abs", "Math/Base"},
      {"AbsSmooth", "Math/Base"},
      {"Blend", "Operator/Blend"},
      {"Blend3", "Operator/Blend"},
      {"BlenderBridge", "Bridges"}, // node sitting directly on a category
      {"Bulkify", "Boundaries"},    // category with no entry in the colour map
      {"Clamp", "Filter/Range"},
      {"Remap", "Filter/Range"},
      {"FillTalus", "Filter/Advanced Filters"},
      {"Thermal", "Erosion/Deposition"},
      {"ValleyFill", "Erosion/Deposition"},
      {"HydraulicParticle", "Erosion/Hydraulic"},
      {"Strata", "Erosion/Stratify"},
      {"AreaRemove", "Terrain Features/Morphology"},
      {"CombineMask", "Terrain Features/Mask Operations"},
      {"ExportHeightmap", "Export"},
      {"Preview", "Debug"},
      {"Noise", "Primitive/Coherent"},
      {"CellularNoise", "Primitive/Coherent"},
      {"Band", "Primitive/Function"},
      {"Brush", "Primitive/Authoring"},
  };
}

std::map<std::string, QColor> sample_colors()
{
  return {{"Math", QColor(0, 43, 54)}, // near black in the real registry
          {"Operator", QColor(108, 113, 196)},
          {"Filter", QColor(108, 113, 196)},
          {"Erosion", QColor(203, 75, 22)},
          {"Debug", QColor(200, 0, 0)},
          {"Primitive", QColor(42, 161, 152)}};
}

bool find_leaf(const PaletteTreeNode *node, const QString &text)
{
  if (!node)
    return false;
  if (std::find(node->leaves.begin(), node->leaves.end(), text) != node->leaves.end())
    return true;
  for (const auto &child : node->children)
    if (find_leaf(child.get(), text))
      return true;
  return false;
}

int count_leaves(const PaletteTreeNode *node) { return node ? node->total_leaves() : 0; }

void write_config(const QString &path, const std::string &body)
{
  std::ofstream file(path.toStdString());
  file << body;
}

} // namespace

// =====================================
// interface scale
// =====================================

void test_scale_sanitizing()
{
  section("interface scale: validation");

  bool clean = false;

  check(ui_scale::sanitize(1.25, &clean) == 1.25 && clean, "an in-range factor is kept");

  check(ui_scale::sanitize(std::numeric_limits<double>::quiet_NaN()) ==
            ui_scale::kDefault,
        "NaN falls back to 1.00");
  check(ui_scale::sanitize(std::numeric_limits<double>::infinity()) ==
            ui_scale::kDefault,
        "infinity falls back to 1.00");
  check(ui_scale::sanitize(-std::numeric_limits<double>::infinity()) ==
            ui_scale::kDefault,
        "negative infinity falls back to 1.00");

  check(ui_scale::sanitize(9.0, &clean) == ui_scale::kMax && !clean,
        "a too-large factor clamps to the maximum and is reported as corrected");
  check(ui_scale::sanitize(0.01, &clean) == ui_scale::kMin && !clean,
        "a too-small factor clamps to the minimum");
  check(ui_scale::sanitize(-4.0) == ui_scale::kMin, "a negative factor clamps up");
  check(ui_scale::sanitize(0.0) == ui_scale::kMin, "zero clamps up");

  // the property that makes repeated changes safe: sanitize is idempotent, so
  // storing and re-reading a value can never walk it anywhere
  for (const double value : {0.5, 0.83, 1.0, 1.25, 2.4, 3.0})
    check(ui_scale::sanitize(ui_scale::sanitize(value)) == ui_scale::sanitize(value),
          "sanitize is idempotent for " + std::to_string(value));
}

void test_scale_never_compounds()
{
  section("interface scale: repeated changes and reset");

  QTemporaryDir dir;
  const QString config = dir.filePath("hesiod.json");

  // a settings round trip is: sanitize on write, sanitize on read. Doing it
  // repeatedly must land exactly where a single jump would.
  double running = ui_scale::kDefault;

  for (const double requested : {1.25, 1.5, 0.75, 2.0, 2.0, 1.0})
  {
    write_config(config,
                 "{\"app_settings\": {\"interface.ui_scale\": " +
                     std::to_string(ui_scale::sanitize(requested)) + "}}");
    running = ui_scale::scale_from_config(config.toStdString());

    check(std::abs(running - requested) < 1e-9,
          "setting " + std::to_string(requested) + " reads back unchanged");
  }

  check(std::abs(running - ui_scale::kDefault) < 1e-9,
        "reset to 1.00 after five changes lands exactly on 1.00");

  // the same sequence applied in one step gives the same answer
  write_config(config, "{\"app_settings\": {\"interface.ui_scale\": 2.0}}");
  const double direct = ui_scale::scale_from_config(config.toStdString());
  write_config(config, "{\"app_settings\": {\"interface.ui_scale\": 2.0}}");
  const double after_history = ui_scale::scale_from_config(config.toStdString());
  check(direct == after_history, "the factor does not depend on the previous value");
}

void test_scale_malformed_config()
{
  section("interface scale: malformed persisted values");

  QTemporaryDir dir;
  const QString config = dir.filePath("hesiod.json");

  check(ui_scale::scale_from_config(dir.filePath("nope.json").toStdString()) ==
            ui_scale::kDefault,
        "a missing config gives 1.00");

  check(ui_scale::scale_from_config("") == ui_scale::kDefault,
        "an empty path gives 1.00");

  write_config(config, "{ this is not json");
  check(ui_scale::scale_from_config(config.toStdString()) == ui_scale::kDefault,
        "a truncated config gives 1.00 instead of throwing");

  write_config(config, "{}");
  check(ui_scale::scale_from_config(config.toStdString()) == ui_scale::kDefault,
        "a config without app_settings gives 1.00");

  write_config(config, "{\"app_settings\": {}}");
  check(ui_scale::scale_from_config(config.toStdString()) == ui_scale::kDefault,
        "a config without the key gives 1.00");

  write_config(config, "{\"app_settings\": {\"interface.ui_scale\": \"huge\"}}");
  check(ui_scale::scale_from_config(config.toStdString()) == ui_scale::kDefault,
        "a string factor gives 1.00");

  write_config(config, "{\"app_settings\": {\"interface.ui_scale\": null}}");
  check(ui_scale::scale_from_config(config.toStdString()) == ui_scale::kDefault,
        "a null factor gives 1.00");

  write_config(config, "{\"app_settings\": {\"interface.ui_scale\": {\"x\": 2}}}");
  check(ui_scale::scale_from_config(config.toStdString()) == ui_scale::kDefault,
        "an object factor gives 1.00");

  write_config(config, "{\"app_settings\": {\"interface.ui_scale\": 1e9}}");
  check(ui_scale::scale_from_config(config.toStdString()) == ui_scale::kMax,
        "an absurd factor clamps to the maximum rather than making the app unusable");

  write_config(config, "{\"app_settings\": {\"interface.ui_scale\": -2}}");
  check(ui_scale::scale_from_config(config.toStdString()) == ui_scale::kMin,
        "a negative factor clamps to the minimum");

  write_config(config, "{\"app_settings\": {\"interface.ui_scale\": 1.4}}");
  check(std::abs(ui_scale::scale_from_config(config.toStdString()) - 1.4) < 1e-9,
        "a good factor still reads back");
}

void test_scale_environment_override()
{
  section("interface scale: environment override");

  const QByteArray original = qgetenv("QT_SCALE_FACTOR");
  const bool       had_original = qEnvironmentVariableIsSet("QT_SCALE_FACTOR");

  qunsetenv("QT_SCALE_FACTOR");
  {
    const ui_scale::Resolution r = ui_scale::apply_scale(1.5);
    check(!r.environment_override, "with nothing in the environment there is no override");
    check(r.configured == 1.5 && r.effective == 1.5,
          "the preference is both configured and effective");
    check(qgetenv("QT_SCALE_FACTOR").toDouble() == 1.5,
          "QT_SCALE_FACTOR is set from the preference");
    check(ui_scale::session_scale() == 1.5, "session_scale reports the applied factor");
  }

  // the misleading case: an override is in force, so the preference is *not*
  // what the process runs at and must not be reported as if it were
  qputenv("QT_SCALE_FACTOR", "2.5");
  {
    const ui_scale::Resolution r = ui_scale::apply_scale(1.25);
    check(r.environment_override, "an existing QT_SCALE_FACTOR is flagged as an override");
    check(qgetenv("QT_SCALE_FACTOR") == QByteArray("2.5"),
          "the external value is preserved, not overwritten");
    check(r.configured == 1.25, "the preference is still reported separately");
    check(r.effective == 2.5, "the effective factor is the environment's");
    check(ui_scale::session_scale() == 2.5,
          "session_scale no longer claims the preference is active");
    check(ui_scale::session_resolution().environment_override,
          "the override is visible to the settings dialog");
  }

  // Qt ignores a factor it cannot use, so the process really does run at 1.00
  qputenv("QT_SCALE_FACTOR", "not-a-number");
  {
    const ui_scale::Resolution r = ui_scale::apply_scale(2.0);
    check(r.environment_override, "an unparseable override is still an override");
    check(r.effective == ui_scale::kDefault,
          "an unparseable override means the process runs at 1.00");
    check(qgetenv("QT_SCALE_FACTOR") == QByteArray("not-a-number"),
          "an unparseable override is still left alone");
  }

  qputenv("QT_SCALE_FACTOR", "0");
  check(ui_scale::apply_scale(2.0).effective == ui_scale::kDefault,
        "a zero override means 1.00");

  qputenv("QT_SCALE_FACTOR", "-1");
  check(ui_scale::apply_scale(2.0).effective == ui_scale::kDefault,
        "a negative override means 1.00");

  qputenv("QT_SCALE_FACTOR", "5");
  {
    const ui_scale::Resolution r = ui_scale::apply_scale(1.0);
    check(r.effective == 5.0,
          "an override beyond our supported range is reported as-is, not clamped");
    check(qgetenv("QT_SCALE_FACTOR") == QByteArray("5"),
          "and is not rewritten into our range");
  }

  // A fractional factor has to survive the round trip through the environment
  // exactly. 'g' formatting can emit an exponent, and a non-C locale can emit a
  // comma, both of which Qt reparses as something else entirely -- 0.9 arriving
  // as 0 or 9 is the difference between a slightly smaller interface and an
  // unusable one.
  qunsetenv("QT_SCALE_FACTOR");
  for (const double factor : {0.5, 0.75, 0.9, 1.05, 1.25, 2.5, 3.0})
  {
    ui_scale::apply_scale(factor);

    const QByteArray written = qgetenv("QT_SCALE_FACTOR");

    check(std::abs(written.toDouble() - factor) < 1e-9,
          "a fractional scale reaches Qt unchanged");
    check(!written.contains('e') && !written.contains('E'),
          "the factor is never written in exponent form");
    check(!written.contains(','),
          "the factor never carries a locale decimal comma");

    qunsetenv("QT_SCALE_FACTOR");
  }

  if (had_original)
    qputenv("QT_SCALE_FACTOR", original);
  else
    qunsetenv("QT_SCALE_FACTOR");

  ui_scale::apply_scale(ui_scale::kDefault);
}

void test_executable_path()
{
  section("interface scale: executable path");

  const QString dir = QString::fromStdString(ui_scale::executable_dir(nullptr));

  check(!dir.isEmpty(), "the executable directory resolves without argv[0]");
  check(QDir(dir).exists(), "it names a directory that exists");
  check(QDir(dir).canonicalPath() ==
            QDir(QFileInfo(QCoreApplication::applicationFilePath()).absolutePath())
                .canonicalPath(),
        "it matches what Qt reports once the application exists");

  // a launch through PATH hands us a bare name; resolving that against the
  // working directory would look for the portable config in the wrong place
  check(QString::fromStdString(ui_scale::executable_dir("hesiod.exe")) == dir,
        "a bare argv[0] does not move the resolved directory");
  check(QString::fromStdString(ui_scale::executable_dir("../../hesiod.exe")) == dir,
        "a relative argv[0] does not move it either");

  check(QString::fromStdString(ui_scale::startup_config_path(nullptr))
            .endsWith("hesiod.json"),
        "the resolved config path names hesiod.json");
}

// =====================================
// settings dialog
// =====================================

QWidget *make_settings_stub(int rows)
{
  auto *widget = new QWidget;
  auto *form = new QFormLayout(widget);
  form->setRowWrapPolicy(QFormLayout::WrapLongRows);

  for (int i = 0; i < rows; ++i)
    form->addRow(QString("A settings label of realistic length, number %1").arg(i),
                 new QCheckBox);

  return widget;
}

void test_settings_dialog()
{
  section("settings dialog: scrolling and screen cap");

  QWidget  *content = make_settings_stub(80);
  const int content_height = content->sizeHint().height();

  ScrollableDialog dialog(content, "Application Settings");

  check(dialog.scroll_area() != nullptr, "the content is inside a scroll area");
  check(dialog.scroll_area()->widgetResizable(),
        "the scroll area resizes its widget to the viewport, so rows reflow");
  check(dialog.scroll_area()->widget() == content,
        "the settings pane is the scrolled widget");
  check(dialog.button_box() != nullptr, "the dialog has a button box");
  check(!dialog.scroll_area()->isAncestorOf(dialog.button_box()),
        "OK sits outside the scroll area, so it cannot scroll out of reach");
  check(dialog.button_box()->button(QDialogButtonBox::Ok) != nullptr,
        "the OK button exists");

  // a screen far smaller than the content: this is the 200%-on-a-laptop case
  const QRect tiny(0, 0, 600, 400);

  dialog.show();
  dialog.fit_to(tiny);
  QApplication::processEvents();

  check(content_height > tiny.height(),
        "the stub content really is taller than the test screen");
  check(dialog.height() <= tiny.height(), "the dialog is not taller than the screen");
  check(dialog.width() <= tiny.width(), "the dialog is not wider than the screen");
  check(tiny.contains(dialog.geometry()),
        "the whole dialog sits inside the screen rectangle");

  QScrollBar *vbar = dialog.scroll_area()->verticalScrollBar();
  check(vbar->maximum() > 0, "the content scrolls rather than being clipped");
  vbar->setValue(vbar->maximum());
  QApplication::processEvents();
  check(vbar->value() == vbar->maximum(), "the last row can be scrolled to");

  check(dialog.button_box()->isVisible(), "OK is visible");
  check(dialog.rect().contains(dialog.button_box()->geometry()),
        "OK stays inside the dialog no matter how far the content is scrolled");

  dialog.hide();

  // horizontal overflow must be pannable, not a reason for a control to be
  // unreachable
  auto *wide = new QWidget;
  auto *wide_layout = new QHBoxLayout(wide);
  wide_layout->addWidget(new QLabel(QString(400, QChar('W'))));

  ScrollableDialog wide_dialog(wide, "Wide content");
  wide_dialog.show();
  wide_dialog.fit_to(tiny);
  QApplication::processEvents();

  check(wide_dialog.width() <= tiny.width(),
        "a pane wider than the screen does not widen the dialog past it");
  check(wide_dialog.scroll_area()->horizontalScrollBar()->maximum() > 0,
        "a pane wider than the screen can be scrolled sideways");
  check(wide_dialog.button_box()->isVisible(),
        "OK is still reachable with horizontal overflow");

  wide_dialog.hide();

  // and against the screen this process actually has, at whatever scale it is
  // running: the same clamp has to hold there, which is the case that broke
  ScrollableDialog real_dialog(make_settings_stub(80), "Application Settings");
  real_dialog.show();
  QApplication::processEvents();

  const QRect available = real_dialog.available_screen_rect();
  check(real_dialog.height() <= available.height(),
        "on this process's real screen the dialog is not taller than it");
  check(real_dialog.width() <= available.width(),
        "and not wider than it");
  check(real_dialog.button_box()->isVisible(),
        "OK is on screen at this process's interface scale");

  real_dialog.hide();
}

// =====================================
// node palette sidebar
// =====================================

void test_category_completeness()
{
  section("sidebar: categories and node coverage");

  const auto inventory = sample_inventory();

  NodePaletteSidebar sidebar(inventory, sample_colors(), NodePalettePalette{});

  // the rail is exactly the set of distinct top-level categories
  std::set<QString> expected;
  for (const auto &[type, path] : inventory)
    expected.insert(QString::fromStdString(path).split('/').front());

  const QStringList names = sidebar.category_names();
  check(!names.isEmpty() && names.front() == "Favorite",
        "Favorite is displayed first in the category rail");
  check(names.size() == static_cast<int>(expected.size()) + 1,
        "one rail button for Favorite plus one per top-level category");

  bool all_named = true;
  for (int i = 1; i < names.size(); ++i)
    all_named &= expected.count(names.at(i)) > 0;
  check(all_named, "every non-Favorite rail button names a real category");

  // no node may be unreachable: that is the failure mode of a hand-written menu
  const std::vector<std::string> reachable = sidebar.all_node_types();
  check(reachable.size() == inventory.size(),
        "every node in the inventory is reachable from the rail");

  bool every_node_present = true;
  for (const auto &[type, path] : inventory)
    every_node_present &= std::find(reachable.begin(), reachable.end(), type) !=
                          reachable.end();
  check(every_node_present, "no node type is missing from the flyouts");

  // and the non-Favorite cards' trees hold those nodes, not just the bookkeeping vectors
  int leaves = 0;
  for (int i = 1; i < sidebar.category_count(); ++i)
    leaves += count_leaves(sidebar.tree_at(i));
  check(leaves == static_cast<int>(inventory.size()),
        "the flyout cards list exactly the inventory's nodes");

  // a deep path becomes nested submenus, not a flattened list
  const int erosion = names.indexOf("Erosion");
  check(erosion >= 0, "the Erosion category exists");
  if (erosion >= 0)
  {
    const PaletteTreeNode *tree = sidebar.tree_at(erosion);
    check(tree && tree->children.size() == 3, "Erosion has one sub-list per subcategory");
    check(find_leaf(tree, "Thermal"), "a node two levels deep is present in the flyout tree");
  }

  // a category the colour map does not name still gets a usable, stable accent
  const int boundaries = names.indexOf("Boundaries");
  check(boundaries >= 0, "an uncoloured category still gets a rail button");
  if (boundaries >= 0)
    check(sidebar.node_types_at(boundaries) == std::vector<std::string>{"Bulkify"},
          "an uncoloured category still lists its nodes");

  // a node sitting directly on a category is reachable without a submenu
  const int bridges = names.indexOf("Bridges");
  if (bridges >= 0)
  {
    const PaletteTreeNode *tree = sidebar.tree_at(bridges);
    check(tree && tree->children.empty() && tree->leaves.size() == 1 &&
              tree->leaves.front() == "BlenderBridge",
          "a node on a category root is a direct flyout entry");
  }
}

void test_node_creation_signal()
{
  section("sidebar: node creation");

  NodePaletteSidebar sidebar(sample_inventory(), sample_colors(), NodePalettePalette{});

  QSignalSpy spy(&sidebar, &NodePaletteSidebar::node_type_selected);

  const int erosion = sidebar.category_names().indexOf("Erosion");
  check(find_leaf(sidebar.tree_at(erosion), "Thermal"), "the Thermal node is listed");

  // open the flyout first, then pick from it as a click on its row does
  sidebar.open_category(erosion);
  check(sidebar.open_category_index() == erosion, "erosion category is open");
  check(sidebar.button_at(erosion)->is_open(), "erosion button is open before selection");

  PaletteFlyoutCard *card = sidebar.flyout_card();
  check(card != nullptr && card->is_open(), "opening a category shows its card");

  if (card)
  {
    card->pick("Thermal");
    check(spy.count() == 1, "triggering a flyout entry requests one node");
    if (spy.count() == 1)
      check(spy.front().front().value<std::string>() == "Thermal",
            "the requested node type is the one that was picked");
    check(sidebar.open_category_index() == -1, "selecting a node closes the flyout");
    check(!sidebar.button_at(erosion)->is_open(),
          "selecting a node unmarks the rail button as open");
  }

  // a node in a sub-list works the same once its category is open again
  check(find_leaf(sidebar.tree_at(erosion), "HydraulicParticle"),
        "the nested HydraulicParticle node is listed");
  sidebar.open_category(erosion);
  if (card)
  {
    card->pick("HydraulicParticle");
    check(spy.count() == 2, "a nested entry requests a node too");
  }
}

void test_search()
{
  section("sidebar: search");

  NodePaletteSidebar sidebar(sample_inventory(), sample_colors(), NodePalettePalette{});

  QLineEdit *field = sidebar.search_field();
  check(field != nullptr, "the rail has a search field");

  QCompleter *completer = field ? field->completer() : nullptr;
  check(completer != nullptr, "the search field is backed by a completer");

  if (!completer)
    return;

  check(completer->filterMode() == Qt::MatchContains,
        "search matches anywhere in the entry, not just as a prefix");
  check(completer->caseSensitivity() == Qt::CaseInsensitive,
        "search is case insensitive");

  completer->setCompletionPrefix("thermal");
  check(completer->completionCount() == 1, "searching a node name finds it");

  // the category is part of the searchable text, so a family search works
  completer->setCompletionPrefix("Erosion");
  check(completer->completionCount() == 4,
        "searching a category finds every node in it");

  completer->setCompletionPrefix("zzzz");
  check(completer->completionCount() == 0, "a nonsense query finds nothing");

  QSignalSpy spy(&sidebar, &NodePaletteSidebar::node_type_selected);
  field->setText("Clamp");
  QTest::keyClick(field, Qt::Key_Return);
  check(spy.count() == 1, "Enter on an exact node name creates it");
  check(field->text().isEmpty(), "the field clears after creating a node");
}

void test_flyout_geometry()
{
  section("sidebar: flyout geometry at scale");

  // a deliberately oversized style stands in for a large interface scale: the
  // flyout must still land on the screen and become scrollable rather than
  // running off the bottom
  NodePalettePalette style;
  style.button_height = 92;
  style.flyout_row_height = 76;
  style.icon_size = 44;
  style.rail_padding = 18;

  // an inventory big enough that one category cannot fit on the test screen,
  // its nodes directly on the category: under a sub-category the first card
  // would hold a single row
  std::map<std::string, std::string> inventory;
  for (int i = 0; i < 120; ++i)
    inventory["Node" + std::to_string(i)] = "Primitive";

  NodePaletteSidebar sidebar(inventory, sample_colors(), style);
  sidebar.resize(240, 300); // a short, narrow panel
  sidebar.show();
  QApplication::processEvents();

  const QRect available = QApplication::primaryScreen()->availableGeometry();

  const int primitive = sidebar.category_names().indexOf("Primitive");
  check(primitive > 0, "Primitive sits after Favorite in the rail");
  sidebar.open_category(primitive);
  QApplication::processEvents();

  PaletteFlyoutCard *card = sidebar.flyout_card();
  check(card != nullptr && card->isVisible(), "the flyout opened");
  check(sidebar.open_category_index() == primitive,
        "the rail knows which flyout is open");
  check(sidebar.button_at(primitive)->is_open(),
        "the open category is marked on the rail");
  if (!card)
    return;

  check(card->scrolls(), "a category taller than its card scrolls");

  const QRect geom = card->geometry();
  check(available.contains(geom, /*proper*/ false) ||
            (geom.top() >= available.top() && geom.bottom() <= available.bottom() &&
             geom.left() >= available.left() && geom.right() <= available.right()),
        "the flyout stays inside the available screen area");
  check(geom.height() <= available.height(),
        "the flyout is never taller than the screen (it scrolls instead)");

  sidebar.close_flyout();
  QApplication::processEvents();
  check(!card->is_open(), "closing the flyout closes its card");
  check(sidebar.open_category_index() == -1, "the rail forgets the closed flyout");
  check(!sidebar.button_at(primitive)->is_open(),
        "the rail button returns to its resting state");

  // the rail itself has to stay reachable in a short panel
  auto *scroll = sidebar.findChild<QScrollArea *>();
  check(scroll != nullptr, "the category rail lives in a scroll area");
  if (scroll)
  {
    scroll->widget()->adjustSize();
    QApplication::processEvents();
    check(scroll->verticalScrollBar()->maximum() > 0 ||
              scroll->widget()->height() <= scroll->viewport()->height(),
          "categories that do not fit can be scrolled to");
  }

  sidebar.hide();
}

void test_flyout_close_paths()
{
  section("sidebar: every way the flyout closes clears the rail");

  NodePalettePalette style;
  style.animations = false;

  NodePaletteSidebar sidebar(sample_inventory(), sample_colors(), style);
  sidebar.resize(240, 600);
  sidebar.show();
  QApplication::processEvents();

  sidebar.open_category(1);
  QApplication::processEvents();

  PaletteFlyoutCard  *card = sidebar.flyout_card();
  CategoryRailButton *button = sidebar.button_at(1);
  check(card != nullptr && card->is_open(), "the flyout opened");
  if (!card || !button)
    return;

  QTest::mouseClick(card, Qt::RightButton, Qt::NoModifier, card->rect().center());
  QApplication::processEvents();
  check(card->is_open(), "a right-click inside the card keeps it open");
  check(sidebar.open_category_index() == 1 && button->is_open(),
        "after a right-click inside the card the rail still marks its category");

  // the card closing on its own, not through the library
  card->dismiss();
  QApplication::processEvents();
  check(sidebar.open_category_index() == -1,
        "the card closing on its own clears the open category");
  check(!button->is_open(), "the card closing on its own lets the rail button rest");

  sidebar.open_category(1);
  QApplication::processEvents();
  QTest::keyClick(&sidebar, Qt::Key_Escape);
  QApplication::processEvents();
  check(!card->is_open() && !button->is_open() && sidebar.open_category_index() == -1,
        "Escape closes the card and clears the rail");

  sidebar.open_category(1);
  QApplication::processEvents();
  const std::vector<std::string> types = sidebar.node_types_at(1);
  if (!types.empty())
    card->pick(QString::fromStdString(types.front()));
  QApplication::processEvents();
  check(!types.empty() && !card->is_open() && !button->is_open() &&
            sidebar.open_category_index() == -1,
        "picking a node closes the card and clears the rail");

  sidebar.hide();
}

void test_animation_toggle()
{
  section("sidebar: animations");

  NodePalettePalette style;
  style.animations = true;
  style.animation_ms = 400;

  NodePaletteSidebar sidebar(sample_inventory(), sample_colors(), style);
  sidebar.resize(240, 600);
  sidebar.show();
  QApplication::processEvents();

  CategoryRailButton *button = sidebar.button_at(0);
  check(button->current_surface() == style.surface, "a resting button uses the surface");

  auto hover = [](CategoryRailButton *b, bool on)
  {
    if (on)
    {
      QEnterEvent event(QPointF(1, 1), QPointF(1, 1), QPointF(1, 1));
      QApplication::sendEvent(b, &event);
    }
    else
    {
      QEvent event(QEvent::Leave);
      QApplication::sendEvent(b, &event);
    }
  };

  hover(button, true);
  check(button->current_surface() != style.surface_hover,
        "with animations on the hover colour is faded into, not jumped to");

  // switching animations off has to settle whatever is running, immediately
  NodePalettePalette still = style;
  still.animations = false;
  sidebar.set_style(still);
  check(button->current_surface() == still.surface_hover,
        "disabling animations lands on the hover colour at once");

  hover(button, false);
  check(button->current_surface() == still.surface,
        "with animations off, leaving settles immediately too");

  hover(button, true);
  check(button->current_surface() == still.surface_hover,
        "and entering settles immediately too");

  sidebar.hide();
}

void test_hover_quick_leave()
{
  section("sidebar: hover quick leave");

  NodePalettePalette style;
  style.animations = false;

  NodePaletteSidebar sidebar(sample_inventory(), sample_colors(), style);
  sidebar.resize(240, 600);
  sidebar.show();
  QApplication::processEvents();

  CategoryRailButton *button = sidebar.button_at(0);
  check(button->current_surface() == style.surface, "button starts at base surface");

  // HoverEnter via QEvent
  QEvent hover_enter(QEvent::HoverEnter);
  QApplication::sendEvent(button, &hover_enter);
  check(button->current_surface() == style.surface_hover,
        "HoverEnter transitions button to hover surface");

  // Quick HoverLeave via QEvent::HoverLeave
  QEvent hover_leave(QEvent::HoverLeave);
  QApplication::sendEvent(button, &hover_leave);
  check(button->current_surface() == style.surface,
        "HoverLeave immediately reverses highlight to base surface");

  // QEnterEvent followed quickly by QEvent::Leave
  QEnterEvent enter_event(QPointF(1, 1), QPointF(1, 1), QPointF(1, 1));
  QApplication::sendEvent(button, &enter_event);
  check(button->current_surface() == style.surface_hover,
        "EnterEvent transitions button to hover surface");

  QEvent leave_event(QEvent::Leave);
  QApplication::sendEvent(button, &leave_event);
  check(button->current_surface() == style.surface,
        "LeaveEvent reverses highlight to base surface");

  // Open category and then close: button must not retain hover highlight
  sidebar.open_category(0);
  check(button->is_open(), "category 0 is open");
  check(button->current_surface() == style.surface_selected, "open button has selected surface");
  sidebar.close_flyout();
  check(!button->is_open(), "category 0 is closed");
  check(button->current_surface() == style.surface,
        "closing flyout returns button to resting surface when not hovered");

  sidebar.hide();

  // Test with animations enabled: rapid enter immediately followed by leave (0ms delay)
  // must stop the fade-in and settle back on base surface, never reaching hover surface.
  NodePalettePalette anim_style;
  anim_style.animations = true;
  anim_style.animation_ms = 400;

  NodePaletteSidebar anim_sidebar(sample_inventory(), sample_colors(), anim_style);
  anim_sidebar.resize(240, 600);
  anim_sidebar.show();
  QApplication::processEvents();

  CategoryRailButton *anim_button = anim_sidebar.button_at(0);
  check(anim_button->current_surface() == anim_style.surface,
        "animated button starts at base surface");

  // Instant enter then leave before animation ticks
  QApplication::sendEvent(anim_button, &enter_event);
  QApplication::sendEvent(anim_button, &leave_event);
  QTest::qWait(450); // wait longer than animation duration
  check(anim_button->current_surface() == anim_style.surface,
        "instant enter and leave with animations on settles on base surface, not hover surface");

  // Enter, wait a bit, then leave partway
  QApplication::sendEvent(anim_button, &enter_event);
  QTest::qWait(50);
  QApplication::sendEvent(anim_button, &leave_event);
  QTest::qWait(450);
  check(anim_button->current_surface() == anim_style.surface,
        "partway enter and leave with animations on settles back to base surface");

  anim_sidebar.hide();
}

void test_restyle()
{
  section("sidebar: live restyle");

  NodePaletteSidebar sidebar(sample_inventory(), sample_colors(), NodePalettePalette{});

  NodePalettePalette style;
  style.surface = QColor("#101010");
  style.button_height = 64;
  style.button_spacing = 14;
  style.animations = false;

  const int width_before = sidebar.minimumWidth();

  NodePaletteSidebar::restyle_all(style);

  check(sidebar.get_style().surface == QColor("#101010"),
        "a settings change reaches a sidebar that is already open");
  check(sidebar.button_at(0)->current_surface() == QColor("#101010"),
        "the rail buttons repaint with the new surface");
  check(sidebar.button_at(0)->sizeHint().height() == 64,
        "spacing and sizing follow the new style");

  // restyling twice with the same values must not creep: the metrics come from
  // the style every time, they are never multiplied into the widget
  NodePaletteSidebar::restyle_all(style);
  NodePaletteSidebar::restyle_all(style);
  const int width_after = sidebar.minimumWidth();
  NodePaletteSidebar::restyle_all(style);
  check(sidebar.minimumWidth() == width_after,
        "repeated restyles converge instead of compounding");
  (void)width_before;
}

/// Suffix identifying this process's actual Qt scaling, for file names.
QString dpr_tag()
{
  const qreal dpr = QApplication::primaryScreen()->devicePixelRatio();
  return QString::number(dpr, 'f', 2).replace('.', '_');
}

void test_real_dpi()
{
  section("real Qt DPI in this process");

  QScreen    *screen = QApplication::primaryScreen();
  const qreal dpr = screen->devicePixelRatio();
  const QRect available = screen->availableGeometry();

  std::cout << "  ..   QT_SCALE_FACTOR='"
            << qgetenv("QT_SCALE_FACTOR").toStdString() << "' devicePixelRatio " << dpr
            << " available logical geometry " << available.width() << "x"
            << available.height() << "\n";

  check(dpr > 0.0, "the screen reports a usable device pixel ratio");

  // untouched defaults: nothing in this test multiplies a metric, so if a
  // logical size comes out different at a different QT_SCALE_FACTOR then
  // something in the widget is scaling on top of Qt
  const NodePalettePalette style;

  // the nodes go on the category root, not in a subcategory, so the *top-level*
  // flyout is the one that has to be taller than the screen and scroll
  std::map<std::string, std::string> inventory = sample_inventory();
  for (int i = 0; i < 160; ++i)
    inventory["Node" + std::to_string(i)] = "Primitive";

  NodePaletteSidebar sidebar(inventory, sample_colors(), style);
  sidebar.resize(sidebar.minimumWidth(), std::min(600, available.height()));
  sidebar.show();
  QApplication::processEvents();

  check(sidebar.button_at(0)->sizeHint().height() == style.button_height,
        "a rail button's logical height is the style's, whatever the scale");
  check(sidebar.get_style().button_height == style.button_height,
        "the style itself was not rewritten by being applied");
  check(sidebar.get_style().flyout_row_height == style.flyout_row_height,
        "nor was the flyout row height");

  // every flyout, opened through the real popup path at the real scale
  bool all_on_screen = true;
  bool none_too_tall = true;
  int  scrolled = 0;

  for (int i = 0; i < sidebar.category_count(); ++i)
  {
    sidebar.open_category(i);
    QApplication::processEvents();

    PaletteFlyoutCard *card = sidebar.flyout_card();
    if (!card)
      continue;
    QApplication::processEvents();
    QTest::qWait(250); // a card moving to the next category lands first
    const QRect geom = card->geometry();

    const bool inside = geom.left() >= available.left() &&
                        geom.right() <= available.right() &&
                        geom.top() >= available.top() &&
                        geom.bottom() <= available.bottom();

    if (!inside)
      std::cout << "  ..   flyout " << sidebar.category_names().at(i).toStdString()
                << " geometry " << geom.x() << "," << geom.y() << " "
                << geom.width() << "x" << geom.height() << " outside " << available.x()
                << "," << available.y() << " " << available.width() << "x"
                << available.height() << "\n";

    all_on_screen &= inside;
    none_too_tall &= geom.height() <= available.height();

    if (card->scrolls())
      ++scrolled;
  }

  sidebar.close_flyout();

  check(all_on_screen, "every category flyout opens inside the available screen area");
  check(none_too_tall, "no flyout is taller than the screen");
  std::cout << "  ..   " << scrolled << " of " << sidebar.category_count()
            << " flyouts scroll\n";
  check(scrolled > 0,
        "the 160-node category really does overflow its card, so the bounds above "
        "were exercised rather than trivially true");

  sidebar.hide();
}

// The head of the start screen, drawn at this process's device pixel ratio:
// the mark is paths and the name is type, so both must come out with
// antialiased edges and in pure grays on a gray rail.
void render_brand()
{
  section("start screen: the mark and the name");

  ControlTones t;
  t.content = QColor(0x2B, 0x2B, 0x2B);
  t.ink = QColor(0xEB, 0xEB, 0xEB);
  t.ink_faint = QColor(0x8C, 0x8C, 0x8C);

  const qreal dpr = QApplication::primaryScreen()->devicePixelRatio();
  const QSize logical(240, 72);
  QImage      image(logical * dpr, QImage::Format_ARGB32_Premultiplied);
  image.setDevicePixelRatio(dpr);
  image.fill(t.content);
  {
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    draw_brand(p, QPointF(12.0, 10.0), 216.0, t);
  }

  bool gray = true;
  int  edge = 0; // pixels between the rail and the ink: the edges are smooth
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width(); ++x)
    {
      const QColor c = image.pixelColor(x, y);
      gray = gray && c.red() == c.green() && c.green() == c.blue();
      if (c.red() > 0x30 && c.red() < 0xE0)
        ++edge;
    }
  check(gray, "the mark and the name are pure gray");
  check(edge > 50, "the mark and the name have antialiased edges");

  const QString fname = "start-screen-brand-dpr" + dpr_tag() + ".png";
  check(image.save(fname), ("rendered " + fname).toStdString());
}

// The sun dome of the Lighting panel, drawn at this process's device pixel
// ratio for a high and a low sun: a high sun is white light, so the dial stays
// pure gray; a low sun is the orange of qtr::sun_light(). Also the arrow keys.
void test_node_icons()
{
  section("node icons");

  // every node and every category path of the real inventory has a glyph, so
  // the graph, the node picker and the library never fall back for them
  const std::map<std::string, std::string> inventory = get_node_inventory();
  std::set<QString>                        categories;
  std::vector<QString>                     missing;
  for (const auto &[type, path] : inventory)
  {
    if (!has_node_icon(QString::fromStdString(type)))
      missing.push_back(QString::fromStdString(type));

    const QStringList parts = QString::fromStdString(path).split('/');
    categories.insert(parts.front() + "/");
    for (int i = 2; i <= parts.size(); ++i)
      categories.insert(parts.mid(0, i).join('/'));
  }
  for (const QString &category : categories)
    if (!has_node_icon(category))
      missing.push_back(category);

  for (const QString &name : missing)
    std::cout << "  ..   no icon for " << name.toStdString() << "\n";
  check(!inventory.empty() && missing.empty(),
        "every node type and category path has an icon");

  // a top-level category and a node of the same name keep their own glyphs
  check(has_node_icon("Debug") && has_node_icon("Debug/"),
        "a category is told from a node of the same name by its slash");

  const QRectF box(4, 4, 16, 16);
  const QColor gray(200, 200, 200);

  auto drawn = [&](const std::function<bool(QPainter &)> &paint, bool &returned)
  {
    QImage image(24, 24, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    returned = paint(painter);
    painter.end();
    return image;
  };

  bool         returned = true;
  const QImage none = drawn([&](QPainter &p)
                            { return paint_node_icon(p, box, gray, "NoSuchNode"); },
                            returned);
  bool         blank = true;
  for (int y = 0; y < none.height(); ++y)
    for (int x = 0; x < none.width(); ++x)
      blank &= qAlpha(none.pixel(x, y)) == 0;
  check(!returned && blank, "an unknown name returns false and draws nothing");

  // the ink is the color asked for: gray stays gray, and nothing leaves the box
  int  inked = 0;
  bool neutral = true, inside = true;
  for (const char *name : {"Thermal", "Erosion/", "Graph IO/", "SetBorders", "WaterMask"})
  {
    const QImage image = drawn([&](QPainter &p)
                               { return paint_node_icon(p, box, gray, name); },
                               returned);
    check(returned, std::string("the icon of ") + name + " is drawn");
    for (int y = 0; y < image.height(); ++y)
      for (int x = 0; x < image.width(); ++x)
      {
        const QRgb px = image.pixel(x, y);
        if (qAlpha(px) == 0)
          continue;
        ++inked;
        neutral &= qRed(px) == qGreen(px) && qGreen(px) == qBlue(px);
        inside &= box.adjusted(-1, -1, 1, 1).contains(QPointF(x + 0.5, y + 0.5));
      }
  }
  check(inked > 0 && neutral, "a gray icon is drawn in gray only");
  check(inside, "an icon stays inside its box");

  // the library: a node without an icon of its own wears its category's, and
  // a category the set does not know still gets a mark
  const QImage own = drawn(
      [&](QPainter &p)
      {
        draw_node_glyph(p, box, gray, "NoSuchNode", "Erosion");
        return true;
      },
      returned);
  const QImage category = drawn([&](QPainter &p)
                                { return paint_node_icon(p, box, gray, "Erosion/"); },
                                returned);
  check(own == category, "a node without an icon wears its category's glyph");

  const QImage dot = drawn(
      [&](QPainter &p)
      {
        draw_category_glyph(p, box, gray, "NoSuchCategory");
        return true;
      },
      returned);
  check(qAlpha(dot.pixel(12, 12)) > 0, "an unknown category still gets a mark");
}

void render_sun_dome()
{
  section("viewport: the sun dome");

  ControlTones t; // the default Dark theme's grays
  t.sidebar = QColor(0x19, 0x19, 0x19);
  t.card = QColor(0x2B, 0x2B, 0x2B);
  t.field = mix_colors(t.sidebar, t.card, 0.55);
  t.border = QColor(0x3D, 0x3D, 0x3D);
  t.ink = QColor(0xEB, 0xEB, 0xEB);
  t.ink_dim = mix_colors(t.card, t.ink, 0.62);

  const qreal  dpr = QApplication::primaryScreen()->devicePixelRatio();
  const qreal  side = viewport::sun_dome_size;
  const QRectF high_box(0.0, 0.0, side, side);
  const QRectF low_box(side, 0.0, side, side);
  QImage       image(QSize(int(side) * 2, int(side)) * dpr,
               QImage::Format_ARGB32_Premultiplied);
  image.setDevicePixelRatio(dpr);
  image.fill(t.card);
  {
    QPainter p(&image);
    viewport::draw_sun_dome(p, high_box, 135.f, 70.f, true, 0.0, t);
  }

  bool gray = true;
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width() / 2; ++x)
    {
      const QColor c = image.pixelColor(x, y);
      gray = gray && c.red() == c.green() && c.green() == c.blue();
    }
  check(gray, "under a high sun the dome is pure gray");

  {
    QPainter p(&image);
    viewport::draw_sun_dome(p, low_box, -60.f, 3.f, true, 1.0, t);
  }
  const QPointF sun = viewport::sun_dome_position(low_box, -60.f, 3.f);
  const QColor  low = image.pixelColor((sun * dpr).toPoint());
  check(low.red() > low.blue() + 60, "a sun on the horizon is drawn orange");

  const QString fname = "sun-dome-dpr" + dpr_tag() + ".png";
  check(image.save(fname), ("rendered " + fname).toStdString());

  // the arrows push the sun; outward at the rim they are left unused. The
  // widget is never shown, so it does not paint (and needs no app context).
  meta::Attribute<float> azimuth("azimuth", -60.f);
  meta::Attribute<float> elevation("elevation", 3.f);
  viewport::SunDome      dome(&azimuth, &elevation, nullptr);

  QKeyEvent up(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
  QApplication::sendEvent(&dome, &up);
  check(up.isAccepted() && elevation.value() > 3.f, "Up pushes the sun across the dial");

  azimuth.set_value(-90.f);
  elevation.set_value(0.f);
  QKeyEvent left(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier);
  QApplication::sendEvent(&dome, &left);
  check(!left.isAccepted() && elevation.value() == 0.f,
        "Left at the west rim is left to the focus navigator");
}

// Arrows the focused control has no use for move the focus to the control in
// that direction, by place on screen.
void test_focus_navigator()
{
  section("focus navigator: arrows between buttons");

  FocusNavigator::install(*qApp);

  QWidget      window;
  QGridLayout *grid = new QGridLayout(&window);
  QPushButton *b[2][2];
  for (int r = 0; r < 2; ++r)
    for (int c = 0; c < 2; ++c)
    {
      b[r][c] = new QPushButton(QString("%1%2").arg(r).arg(c), &window);
      grid->addWidget(b[r][c], r, c);
    }
  window.resize(240, 120);
  window.show();
  window.activateWindow();
  check(QTest::qWaitForWindowActive(&window), "the test window becomes active");
  QApplication::processEvents();

  b[0][0]->setFocus(Qt::OtherFocusReason);
  QApplication::processEvents();

  QTest::keyClick(QApplication::focusWidget(), Qt::Key_Right);
  check(b[0][1]->hasFocus(), "Right moves to the button on the right");
  QTest::keyClick(QApplication::focusWidget(), Qt::Key_Down);
  check(b[1][1]->hasFocus(), "Down moves to the button below");
  QTest::keyClick(QApplication::focusWidget(), Qt::Key_Left);
  check(b[1][0]->hasFocus(), "Left moves to the button on the left");
  QTest::keyClick(QApplication::focusWidget(), Qt::Key_Left);
  check(b[1][0]->hasFocus(), "an arrow with nothing beyond leaves the focus");
}

void render_reference_images()
{
  section("sidebar: rendered references");

  auto render = [](NodePaletteSidebar &sidebar, const QString &fname)
  {
    sidebar.resize(sidebar.minimumWidth() + 40, 560);
    sidebar.show();
    QApplication::processEvents();

    QImage image(sidebar.size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(QColor("#2b2b2b"));
    QPainter painter(&image);
    sidebar.render(&painter);
    painter.end();

    const bool saved = image.save(fname);
    check(saved, ("rendered " + fname).toStdString());
    sidebar.hide();
  };

  // Named by this process's actual device pixel ratio, and always with the
  // untouched default style: running the binary under several QT_SCALE_FACTOR
  // values then produces a real set of scaled renders. Faking the scale by
  // multiplying the metrics here would only ever show what the metrics do, not
  // what Qt does with them.
  const QString tag = dpr_tag();

  {
    NodePaletteSidebar sidebar(sample_inventory(), sample_colors(), NodePalettePalette{});
    render(sidebar, "ui-palette-rail-dpr" + tag + ".png");
  }

  {
    // the flyout itself, so the neutral surface and the restrained category
    // accent can be looked at rather than described
    NodePaletteSidebar sidebar(sample_inventory(), sample_colors(), NodePalettePalette{});
    sidebar.resize(sidebar.minimumWidth() + 40, 560);
    sidebar.show();
    QApplication::processEvents();

    const int erosion = sidebar.category_names().indexOf("Erosion");
    sidebar.open_category(erosion);
    QApplication::processEvents();

    PaletteFlyoutCard *card = sidebar.flyout_card();
    if (card)
    {
      QTest::qWait(250);
      std::cout << "  ..   flyout logical size " << card->width() << "x" << card->height()
                << "\n";
      check(card->grab().save("ui-palette-flyout-dpr" + tag + ".png"),
            "rendered ui-palette-flyout");

      // the last row is a sub-list: Up from nothing lands on it, Right opens it
      card->key(Qt::Key_Up);
      card->key(Qt::Key_Right);
      PaletteFlyoutCard *sub = card->child_card();
      check(sub != nullptr && sub->is_open(), "Right on a sub-list's row opens its card");
      if (sub)
      {
        QTest::qWait(250);
        check(sub->grab().save("ui-palette-flyout-nodes-dpr" + tag + ".png"),
              "rendered ui-palette-flyout-nodes");
      }
    }

    sidebar.close_flyout();
    sidebar.hide();
  }

  {
    // the settings dialog at this scale, capped to the real screen
    ScrollableDialog dialog(make_settings_stub(40), "Application Settings");
    dialog.show();
    QApplication::processEvents();
    QTest::qWait(80);
    check(dialog.grab().save("ui-settings-dialog-dpr" + tag + ".png"),
          "rendered ui-settings-dialog");
    dialog.hide();
  }
}

void test_child_widget_repainting()
{
  section("windows: fractional-scale child redraws");

  class ObservedWidget : public QWidget
  {
  public:
    using QWidget::QWidget;
    int paints = 0;
    QRegion painted;

  protected:
    void paintEvent(QPaintEvent *event) override
    {
      ++paints;
      painted = event->region();
      QPainter painter(this);
      painter.fillRect(rect(), Qt::darkGray);
    }
  };

  FractionalRepaintFilter filter;
  ObservedWidget window;
  window.resize(300, 300);
  ObservedWidget child(&window);
  child.setAttribute(Qt::WA_OpaquePaintEvent);
  child.setGeometry(30, 140, 180, 100);
  window.show();
  QTest::qWait(100);

  window.paints = 0;
  child.update(QRect(10, 20, 5, 5));
  QTest::qWait(80);
  const QRegion unfiltered_region = child.painted;
  const int unfiltered_window_paints = window.paints;
  check(!QRegion(child.rect()).subtracted(unfiltered_region).isEmpty(),
        "the unfiltered child update exercises a partial paint");

  qApp->installEventFilter(&filter);
  window.paints = 0;
  window.painted = QRegion();
  child.paints = 0;
  child.update(QRect(10, 20, 5, 5));
  QTest::qWait(80);
  check(child.paints > 0, "a child update reaches the window backing store");
  const qreal dpr = window.devicePixelRatioF();
  if (!qFuzzyCompare(dpr, std::round(dpr)))
    // Qt may retain the opaque child's unchanged pixels. The window background
    // must nevertheless join the update, expanding the backing-store damage.
    check(window.paints > 0 &&
              QRegion(window.rect())
                  .subtracted(QRegion(child.geometry()))
                  .subtracted(window.painted)
                  .isEmpty(),
          "a small child update also repaints the window at fractional DPR");
  else
    check(child.painted == unfiltered_region &&
              window.paints == unfiltered_window_paints,
          "integer-DPR windows retain partial child updates");

  const int settled_paints = child.paints;
  const int settled_window_paints = window.paints;
  QTest::qWait(160);
  check(child.paints == settled_paints && window.paints == settled_window_paints,
        "the window does not repaint while idle");
  qApp->removeEventFilter(&filter);
}

void test_menu_repainting()
{
  section("menus: fractional-scale redraws");

  class ObservedMenu : public QMenu
  {
  public:
    int paints = 0;
    QRegion painted;

  protected:
    void paintEvent(QPaintEvent *event) override
    {
      ++paints;
      painted = event->region();
      QMenu::paintEvent(event);
    }
  };

  FractionalRepaintFilter filter;
  qApp->installEventFilter(&filter);
  QWidget owner;
  owner.resize(300, 300);
  owner.show();
  QTest::qWait(80);

  ObservedMenu menu;
  menu.addAction("First");
  QAction *second = menu.addAction("Second");
  menu.addAction("Third");
  menu.popup(owner.mapToGlobal(QPoint(20, 20)));
  QTest::qWait(100);

  menu.paints = 0;
  menu.setActiveAction(second);
  QTest::qWait(80);
  check(menu.paints > 0, "changing the highlighted menu item repaints");
  const qreal dpr = menu.devicePixelRatioF();
  if (!qFuzzyCompare(dpr, std::round(dpr)))
    check(QRegion(menu.rect()).subtracted(menu.painted).isEmpty(),
          "a hover update covers the whole popup at fractional DPR");

  menu.paints = 0;
  menu.update(QRect(10, 10, 5, 5));
  QTest::qWait(80);
  check(menu.paints > 0, "a small dirty region repaints");
  if (!qFuzzyCompare(dpr, std::round(dpr)))
    check(QRegion(menu.rect()).subtracted(menu.painted).isEmpty(),
          "a small dirty region expands to the whole popup at fractional DPR");

  const int settled_paints = menu.paints;
  QTest::qWait(160);
  check(menu.paints == settled_paints, "the popup does not repaint while idle");
  menu.close();
  qApp->removeEventFilter(&filter);
}

void test_favorite_category()
{
  section("sidebar: Favorite category");

  NodePalettePalette style;
  style.animations = false;

  const auto         inventory = sample_inventory();
  NodePaletteSidebar sidebar(inventory, sample_colors(), style);
  sidebar.resize(240, 600);
  sidebar.show();
  QApplication::processEvents();

  check(has_node_icon("Favorite/"), "Favorite/ has a dedicated category icon");
  check(sidebar.category_names().front() == "Favorite",
        "Favorite is the first category in the rail");
  check(sidebar.node_types_at(0).empty(), "Favorite starts empty");

  // opening empty Favorite shows an empty state and handles keys without crashing
  sidebar.open_category(0);
  QApplication::processEvents();
  PaletteFlyoutCard *card = sidebar.flyout_card();
  check(card != nullptr && card->is_open(), "empty Favorite flyout opens cleanly");
  if (card)
  {
    check(card->node() && !card->node()->empty_hint.isEmpty(),
          "empty Favorite flyout carries an empty-state hint");
    check(!card->key(Qt::Key_Return), "Return on empty Favorite does not pick anything");
    card->key(Qt::Key_Down);
    card->key(Qt::Key_Up);
  }
  sidebar.close_flyout();

  // star click inside an original category adds to Favorite without creating the node
  QSignalSpy pick_spy(&sidebar, &NodePaletteSidebar::node_type_selected);
  QSignalSpy fav_spy(&sidebar, &NodePaletteSidebar::favorites_changed);

  const int bridges = sidebar.category_names().indexOf("Bridges");
  check(bridges > 0, "Bridges category exists after Favorite");
  sidebar.open_category(bridges);
  QApplication::processEvents();
  card = sidebar.flyout_card();
  check(card != nullptr && card->is_open(), "Bridges flyout opened");
  if (card)
  {
    const QRectF star_rect = card->star_hit_rect_for_row(0);
    check(!star_rect.isEmpty(), "leaf row exposes a star click target");
    QTest::mouseClick(card, Qt::LeftButton, Qt::NoModifier, star_rect.center().toPoint());
    QApplication::processEvents();

    check(sidebar.is_favorite("BlenderBridge"),
          "clicking the star adds the node to Favorites");
    check(pick_spy.count() == 0, "clicking the star does not emit node_type_selected");
    check(card->is_open(), "clicking the star keeps the flyout open");
    check(fav_spy.count() == 1, "toggling a favorite emits favorites_changed");
  }

  // also favorite nodes from nested categories and verify original categories remain
  // intact
  sidebar.toggle_favorite("Thermal");
  sidebar.toggle_favorite("Clamp");
  check(sidebar.node_types_at(0) ==
            (std::vector<std::string>{"BlenderBridge", "Clamp", "Thermal"}),
        "Favorite lists favorited nodes sorted alphabetically regardless of original "
        "category");

  const int erosion = sidebar.category_names().indexOf("Erosion");
  const int filter = sidebar.category_names().indexOf("Filter");
  check(find_leaf(sidebar.tree_at(erosion), "Thermal"),
        "Thermal remains in its original Erosion category");
  check(find_leaf(sidebar.tree_at(filter), "Clamp"),
        "Clamp remains in its original Filter category");
  check(sidebar.all_node_types().size() == inventory.size(),
        "all_node_types stays deduplicated when favorites are set");

  // picking from Favorite creates the node and closes the flyout
  sidebar.open_category(0);
  QApplication::processEvents();
  card = sidebar.flyout_card();
  if (card)
  {
    card->pick("Thermal");
    check(pick_spy.count() == 1 &&
              pick_spy.front().front().value<std::string>() == "Thermal",
          "picking a node from Favorite creates that node");
    check(!card->is_open(), "picking from Favorite closes the flyout");
  }

  // removing a favorite directly from the open Favorite flyout updates in place
  sidebar.open_category(0);
  QApplication::processEvents();
  card = sidebar.flyout_card();
  if (card)
  {
    const QRectF first_star = card->star_hit_rect_for_row(0); // BlenderBridge
    QTest::mouseClick(card,
                      Qt::LeftButton,
                      Qt::NoModifier,
                      first_star.center().toPoint());
    QApplication::processEvents();

    check(!sidebar.is_favorite("BlenderBridge"),
          "clicking the star inside Favorite removes the node");
    check(card->is_open(), "removing a favorite keeps the Favorite flyout open");
    check(sidebar.node_types_at(0) == (std::vector<std::string>{"Clamp", "Thermal"}),
          "Favorite list updates immediately after removal");
    check(find_leaf(sidebar.tree_at(bridges), "BlenderBridge"),
          "unfavorited node stays accessible in its original category");
  }
  sidebar.close_flyout();

  // multi-sidebar sync: set_all_favorites updates peers without re-emitting
  // favorites_changed
  NodePaletteSidebar peer(inventory, sample_colors(), style);
  QSignalSpy         peer_spy(&peer, &NodePaletteSidebar::favorites_changed);
  NodePaletteSidebar::set_all_favorites({"Thermal", "UnknownLegacyNode"});
  check(peer.node_types_at(0) == (std::vector<std::string>{"Thermal"}),
        "set_all_favorites syncs peer sidebars and ignores unknown node types in UI");
  check(peer.get_favorites() ==
            (std::vector<std::string>{"Thermal", "UnknownLegacyNode"}),
        "unknown persisted favorites are preserved in storage order without loss");
  check(peer_spy.count() == 0,
        "set_all_favorites does not re-emit favorites_changed (no feedback loop)");

  sidebar.hide();
}

void test_favorite_settings_persistence()
{
  section("settings: favorite nodes persistence");

  AppSettings settings;
  check(settings.node_editor.favorite_nodes.empty(), "favorites default to empty");
  check(settings.node_editor.add_favorite_node("Thermal"),
        "adding a favorite returns true");
  check(!settings.node_editor.add_favorite_node("Thermal"),
        "adding a duplicate favorite is a no-op");
  check(!settings.node_editor.add_favorite_node(""), "empty node name is ignored");
  check(settings.node_editor.add_favorite_node("Abs"),
        "adding another favorite keeps sorted");
  check(settings.node_editor.favorite_nodes ==
            (std::vector<std::string>{"Abs", "Thermal"}),
        "favorite_nodes stays sorted");
  check(settings.node_editor.is_favorite_node("Thermal"), "is_favorite_node finds entry");

  // round-trip through JSON
  const nlohmann::json saved = settings.json_to();
  AppSettings          reloaded;
  reloaded.json_from(saved);
  check(reloaded.node_editor.favorite_nodes == settings.node_editor.favorite_nodes,
        "favorite_nodes round-trips through AppSettings JSON");

  // toggle removes then re-adds
  check(!reloaded.node_editor.toggle_favorite_node("Thermal"),
        "toggle removes an existing favorite");
  check(!reloaded.node_editor.is_favorite_node("Thermal"), "removed favorite is absent");
  check(reloaded.node_editor.toggle_favorite_node("Thermal"),
        "toggle re-adds a removed favorite");

  // malformed JSON degrades safely instead of throwing
  AppSettings malformed;
  malformed.node_editor.favorite_nodes = {"KeepMe"};
  nlohmann::json bad = saved;
  bad["node_editor.favorite_nodes"] = 42;
  malformed.json_from(bad);
  check(malformed.node_editor.favorite_nodes.empty(),
        "non-array favorite_nodes resets cleanly without throwing");

  nlohmann::json mixed = saved;
  mixed["node_editor.favorite_nodes"] = nlohmann::json::array(
      {"Thermal", 123, "", "Abs", "Thermal", nullptr});
  malformed.json_from(mixed);
  check(malformed.node_editor.favorite_nodes ==
            (std::vector<std::string>{"Abs", "Thermal"}),
        "malformed entries and duplicates are filtered and sorted on load");

  // older config without the key loads cleanly as empty
  nlohmann::json legacy = saved;
  legacy.erase("node_editor.favorite_nodes");
  malformed.json_from(legacy);
  check(malformed.node_editor.favorite_nodes.empty(),
        "missing favorite_nodes key in legacy config clears to empty cleanly");
}

int main(int argc, char *argv[])
{
  // Startup resolves the portable config before Qt has an application object.
  // Check that path too: applicationDirPath() is not available at that point.
  const std::string startup_executable_dir = ui_scale::executable_dir(nullptr);
  QApplication app(argc, argv);

  check(!startup_executable_dir.empty() &&
            startup_executable_dir == ui_scale::executable_dir(nullptr),
        "the executable directory resolves consistently before QApplication");

  // the sidebar's activation signals carry std::string, like the library tree's
  qRegisterMetaType<std::string>("std::string");
  qRegisterMetaType<std::vector<std::string>>("std::vector<std::string>");

  test_scale_sanitizing();
  test_scale_never_compounds();
  test_scale_malformed_config();
  test_scale_environment_override();
  test_executable_path();

  test_settings_dialog();
  test_child_widget_repainting();
  test_menu_repainting();

  test_category_completeness();
  test_favorite_category();
  test_favorite_settings_persistence();
  test_node_creation_signal();
  test_search();
  test_flyout_geometry();
  test_flyout_close_paths();
  test_animation_toggle();
  test_hover_quick_leave();
  test_restyle();
  test_real_dpi();
  render_reference_images();
  render_brand();
  render_sun_dome();
  test_focus_navigator();
  test_node_icons();

  std::cout << "\n" << (g_failures == 0 ? "ALL PASSED" : "FAILURES") << ": "
            << g_failures << " failing check(s)\n";

  return g_failures == 0 ? 0 : 1;
}

/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <fstream>
#include <set>
#include <tuple>

#include <QDropEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QtTest>

#include <opencv2/imgcodecs.hpp>

#include "highmap/range.hpp"
#include "highmap/virtual_array/virtual_array.hpp"

#include "gnode/graph_worker.hpp"
#include "gnodegui/style.hpp"
#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/graph_editor.hpp"
#include "hesiod/gui/hesiod_node_proxy.hpp"
#include "hesiod/gui/widgets/containers/graph_manager_widget.hpp"
#include "hesiod/gui/widgets/dialogs/node_inspector_widget.hpp"
#include "hesiod/gui/widgets/graph/coord_frame_widget.hpp"
#include "hesiod/gui/widgets/graph/graph_node_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/node_attributes_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/node_library_widget.hpp"
#include "hesiod/gui/widgets/node_widgets/node_palette_sidebar.hpp"
#include "hesiod/gui/widgets/node_widgets/node_widget.hpp"
#include "hesiod/gui/widgets/utils/gui_utils.hpp"
#include "hesiod/model/graph/graph_node.hpp"
#include "hesiod/model/graph_manager/graph_manager.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/node_factory.hpp"
#include "hesiod/model/utils.hpp"

using namespace hesiod;

namespace
{
std::shared_ptr<GraphConfig> small_config()
{
  auto config = std::make_shared<GraphConfig>();
  config->set_shape({8, 8});
  config->set_tiling({1, 1});
  config->set_overlap(0.f);
  config->storage_mode = hmap::StorageMode::VA_RAM;
  return config;
}

bool consistent(GraphNode &graph, gngui::GraphViewer &view)
{
  std::set<std::string> model_ids, view_ids;
  using Edge = std::tuple<std::string, std::string, std::string, std::string>;
  std::set<Edge> model_links, view_links;
  for (const auto &[id, node] : graph.get_nodes())
    model_ids.insert(id);
  const auto json = view.json_to();
  for (const auto &node : json.at("nodes"))
    view_ids.insert(node.at("id").get<std::string>());
  for (const auto &link : graph.get_links())
    model_links.emplace(link.from,
                        graph.get_node(link.from)->get_port_label(link.port_from),
                        link.to,
                        graph.get_node(link.to)->get_port_label(link.port_to));
  for (const auto &link : json.at("links"))
    view_links.emplace(link.at("node_out_id").get<std::string>(),
                       link.at("port_out_id").get<std::string>(),
                       link.at("node_in_id").get<std::string>(),
                       link.at("port_in_id").get<std::string>());
  return model_ids == view_ids && model_links == view_links &&
         view_ids.size() == json.at("nodes").size() &&
         view_links.size() == json.at("links").size();
}

class UnavailableOutputProxy : public HesiodNodeProxy
{
public:
  using HesiodNodeProxy::HesiodNodeProxy;
  std::string get_port_id(int index) const override
  {
    return index == 1 ? "unavailable" : HesiodNodeProxy::get_port_id(index);
  }
};

struct Fixture
{
  std::shared_ptr<GraphConfig> config = small_config();
  std::shared_ptr<GraphNode>   graph = std::make_shared<GraphNode>("test", config);
  gngui::GraphViewer           view;
  int                          updates = 0;
  int                          edits = 0;
  std::map<std::string, int>   computed;
  std::vector<std::string>     created, deleted;
  bool                         notifications_consistent = true;
  bool                         fail_presentation = false;
  bool                         fail_reconnection = false;
  GraphEditor                  editor;

  Fixture() : editor(graph, view, callbacks())
  {
    view.scene()->setParent(&view);
    graph->update_started = [this]() { ++updates; };
    graph->compute_finished = [this](const std::string &id) { ++computed[id]; };
  }

  GraphEditor::NodePresentation callbacks()
  {
    GraphEditor::NodePresentation result;
    result.create = [this](const std::string &id, QPointF position)
    {
      auto              node = graph->get_node_ref_by_id<BaseNode>(id)->get_shared();
      gngui::NodeProxy *proxy = fail_reconnection
                                    ? static_cast<gngui::NodeProxy *>(
                                          new UnavailableOutputProxy(node, &view))
                                    : new HesiodNodeProxy(node, &view);
      view.add_node(proxy, position, id);
      if (fail_presentation)
        throw std::runtime_error("Injected presentation failure");
    };
    result.created = [this](const std::string &id)
    {
      created.push_back(id);
      notifications_consistent &= consistent(*graph, view);
    };
    result.deleted = [this](const std::string &id)
    {
      deleted.push_back(id);
      notifications_consistent &= consistent(*graph, view);
    };
    result.changed = [this]() { ++edits; };
    return result;
  }

  ~Fixture()
  {
    // Destroy links before their node proxies/model references become invalid.
    for (const auto &[id, node] : graph->get_nodes())
      view.erase_node(id);
  }

  void reset_counts()
  {
    updates = 0;
    edits = 0;
    computed.clear();
    created.clear();
    deleted.clear();
  }

  std::string add(const std::string &type = "Thru")
  {
    return editor.add_node(type, QPointF(100 * graph->get_nodes().size(), 50));
  }

  nlohmann::json copy() const
  {
    auto json = view.json_to();
    for (auto &node : json["nodes"])
      node["settings"] = graph->get_node_ref_by_id<BaseNode>(node["id"])->json_to();
    return json;
  }
};
} // namespace

class GraphEditorTest : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void export_filename_replacements_work_without_a_gui_project()
  {
    QVERIFY(!HSD_CTX.project_model);
    auto       config = small_config();
    BaseNode   node("Abs", config);
    const auto replacements = get_standard_replacements(node, "exports/heightmap.png");
    QCOMPARE(replacements.at("{PROJECT}"), std::string());
    QCOMPARE(replacements.at("{FILENAME}"), std::string("heightmap"));
    QCOMPARE(replacements.at("{EXT}"), std::string("png"));
    QCOMPARE(replacements.at("{WIDTH}"), std::string("8"));
  }

  void proxy_preserves_node_identity_and_port_values()
  {
    Fixture     f;
    const auto  id = f.add();
    auto       *node = f.graph->get_node_ref_by_id<BaseNode>(id);
    const auto *proxy = f.view.get_graphics_node_by_id(id)->get_proxy_ref();
    QVERIFY(dynamic_cast<const HesiodNodeProxy *>(proxy));
    QCOMPARE(proxy->get_id(), id);
    QCOMPARE(proxy->get_caption(), std::string("Thru"));
    QCOMPARE(proxy->get_category(), node->get_category());
    QCOMPARE(proxy->get_tool_tip_text(), node->get_documentation_short_html());
    QCOMPARE(proxy->get_nports(), 2);
    QCOMPARE(proxy->get_port_id(0), std::string("input"));
    QCOMPARE(proxy->get_port_id(1), std::string("output"));
    QCOMPARE(proxy->get_port_caption(0), std::string("input"));
    QCOMPARE(proxy->get_port_caption(1), std::string("output"));
    QCOMPARE(proxy->get_port_type(0), gngui::PortType::Input);
    QCOMPARE(proxy->get_port_type(1), gngui::PortType::Output);
    QCOMPARE(proxy->get_data_type(1), std::string(typeid(hmap::VirtualArray).name()));
    QCOMPARE(proxy->get_data_ref(1), node->get_value_ref_void(1));
    node->set_comment("Updated comment");
    QCOMPARE(proxy->get_comment(), std::string("Updated comment"));
    QCOMPARE(f.view.json_to()["nodes"][0]["id"].get<std::string>(), id);
    QCOMPARE(node->json_to()["id"].get<std::string>(), id);
  }

  void proxy_does_not_extend_model_lifetime()
  {
    QObject owner;
    auto    node = std::make_shared<BaseNode>();
    node->set_id("before");
    auto *proxy = new HesiodNodeProxy(node, &owner);
    proxy->set_id("after");
    QCOMPARE(node->get_id(), std::string("after"));
    std::weak_ptr<BaseNode> weak = node;
    node.reset();
    QVERIFY(weak.expired());
    proxy->set_id("expired");
    QVERIFY(proxy->get_id().empty());
    QVERIFY(proxy->get_caption().empty());
    QVERIFY(proxy->get_category().empty());
    QVERIFY(proxy->get_comment().empty());
    QVERIFY(proxy->get_tool_tip_text().empty());
    QCOMPARE(proxy->get_nports(), 0);
    QVERIFY(proxy->get_port_id(0).empty());
    QVERIFY(proxy->get_port_caption(0).empty());
    QVERIFY(proxy->get_data_type(0).empty());
    QCOMPARE(proxy->get_port_type(0), gngui::PortType::Input);
    QVERIFY(proxy->get_data_ref(0) == nullptr);
  }

  void widget_owns_its_node_proxies()
  {
    auto graph = std::make_shared<GraphNode>("owner", small_config());
    QPointer<const gngui::NodeProxy> proxy;
    {
      GraphNodeWidget widget(graph);
      widget.scene()->setParent(&widget);
      const auto id = widget.on_new_node_request("Thru", {});
      proxy = widget.get_graphics_node_by_id(id)->get_proxy_ref();
      QCOMPARE(proxy->parent(), &widget);
      widget.erase_node(id);
      QVERIFY(proxy);
    }
    QVERIFY(proxy.isNull());
    QCOMPARE(graph->get_nodes().size(), size_t(1));
  }

  void nested_batches_compute_only_after_commit()
  {
    Fixture            f;
    GraphEditor::Batch outer(f.editor);
    const auto         source = f.add("Constant");
    const auto         sink = f.add();
    f.editor.connect({source, "output", sink, "input"});
    QCOMPARE(f.updates, 0);
    QVERIFY(f.computed.empty());
    QVERIFY(f.created.empty());
    outer.commit();
    QCOMPARE(f.updates, 1);
    QCOMPARE(f.computed[source], 1);
    QCOMPARE(f.computed[sink], 1);
    QCOMPARE(f.created.size(), size_t(2));
    QCOMPARE(f.edits, 1);
    QVERIFY(f.notifications_consistent);
    QVERIFY(consistent(*f.graph, f.view));
  }

  void initialized_parameters_are_used_by_the_first_compute()
  {
    Fixture    f;
    const auto id = f.editor.add_node("Constant",
                                      {},
                                      [](BaseNode &node)
                                      { node.set_value<float>("value", 0.75f); });
    auto      *value = f.graph->get_node(id)->get_value_ref<hmap::VirtualArray>("output");
    const auto array = value->to_array(f.config->cm_cpu);
    QCOMPARE(array(0, 0), 0.75f);
    QCOMPARE(f.computed[id], 1);
  }

  void export_now_reports_the_files_it_wrote()
  {
    QTemporaryDir               tmp_dir;
    const std::filesystem::path dir = tmp_dir.path().toStdString();

    Fixture    f;
    const auto in = f.add("Constant");
    const auto png = f.add("ExportHeightmap");
    const auto tiles = f.add("ExportTiled");

    auto *p_png = f.graph->get_node_ref_by_id<BaseNode>(png);
    auto *p_tiles = f.graph->get_node_ref_by_id<BaseNode>(tiles);

    for (auto *p_node : {p_png, p_tiles})
    {
      p_node->set_value<bool>("auto_export", false);
      p_node->set_value<std::filesystem::path>("fname", dir / "out.png");
    }
    p_tiles->set_value<int>("tiling.x", 2);
    p_tiles->set_value<int>("tiling.y", 2);

    // not connected
    ExportResult result = p_png->export_now();
    QVERIFY(result.files.empty());
    QVERIFY(!result.failed);

    QVERIFY(f.editor.connect({in, "output", png, "input"}));
    QVERIFY(f.editor.connect({in, "output", tiles, "input"}));
    QVERIFY(std::filesystem::is_empty(dir));

    result = p_png->export_now();
    QVERIFY(!result.failed);
    QCOMPARE(result.files.size(), size_t(1));
    QVERIFY(std::filesystem::exists(result.files.front()));

    result = p_tiles->export_now();
    QVERIFY(!result.failed);
    QCOMPARE(result.files.size(), size_t(4));

    // a one-off: auto export stays off
    QVERIFY(!p_png->val<bool>("auto_export"));
    QVERIFY(!p_png->is_export_forced());
  }

  void rejected_connection_preserves_input_data_and_scene_data()
  {
    QTest::addColumn<int>("reason");
    QTest::newRow("missing-port") << 0;
    QTest::newRow("wrong-direction") << 1;
    QTest::newRow("wrong-type") << 2;
    QTest::newRow("cycle") << 3;
    QTest::newRow("missing-node") << 4;
  }

  void rejected_connection_preserves_input_data_and_scene()
  {
    QFETCH(int, reason);
    Fixture    f;
    const auto a = f.add();
    const auto b = f.add();
    const auto c = f.add();
    f.editor.connect({a, "output", b, "input"});
    f.editor.connect({b, "output", c, "input"});
    // Add a deliberately different data type before constructing its graphics.
    const auto wrong = f.editor.add_node(
        "Thru",
        {},
        [](BaseNode &node) { node.add_port<float>(gnode::PortType::OUT, "float"); });
    auto      *input = f.graph->get_node(b)->get_value_ref<hmap::VirtualArray>("input");
    const auto before = f.view.json_to();
    f.reset_counts();
    GraphEditor::Link link{c, "output", b, "input"};
    if (reason == 0)
      link.port_out = "missing";
    if (reason == 1)
      link.port_out = "input";
    if (reason == 2)
    {
      link.node_out = wrong;
      link.port_out = "float";
    }
    if (reason == 4)
      link.node_out = "missing";
    QVERIFY_EXCEPTION_THROWN(f.editor.connect(link), std::invalid_argument);
    QVERIFY(f.view.json_to() == before);
    QCOMPARE(f.edits, 0);
    QCOMPARE(f.graph->get_node(b)->get_value_ref<hmap::VirtualArray>("input"), input);
    QCOMPARE(f.updates, 0);
    QVERIFY(consistent(*f.graph, f.view));
  }

  void connection_replacement_and_duplicate()
  {
    Fixture    f;
    const auto a = f.add(), b = f.add(), c = f.add();
    f.editor.connect({a, "output", b, "input"});
    f.reset_counts();
    QVERIFY(f.editor.connect({c, "output", b, "input"}));
    QCOMPARE(f.updates, 1);
    QCOMPARE(f.graph->get_links().size(), size_t(1));
    QCOMPARE(f.graph->get_node(b)->get_value_ref<hmap::VirtualArray>("input"),
             f.graph->get_node(c)->get_value_ref<hmap::VirtualArray>("output"));
    QVERIFY(!f.editor.connect({c, "output", b, "input"}));
    QCOMPARE(f.updates, 1);
    QCOMPARE(f.edits, 1);
    QVERIFY(consistent(*f.graph, f.view));
  }

  void deletion_batches_shared_links_and_recomputes_survivors()
  {
    Fixture    f;
    const auto a = f.add(), b = f.add(), c = f.add();
    f.editor.connect({a, "output", b, "input"});
    f.editor.connect({b, "output", c, "input"});
    f.reset_counts();
    QSignalSpy legacy_nodes(&f.view, &gngui::GraphViewer::node_deleted);
    QSignalSpy legacy_links(&f.view, &gngui::GraphViewer::connection_deleted);
    f.editor.erase({a, b, a}, {{a, "output", b, "input"}});
    QCOMPARE(f.updates, 1);
    QCOMPARE(f.deleted.size(), size_t(2));
    QCOMPARE(f.computed.size(), size_t(1));
    QCOMPARE(f.computed[c], 1);
    QVERIFY(!f.graph->get_node(c)->get_value_ref<hmap::VirtualArray>("input"));
    QCOMPARE(legacy_nodes.count(), 0);
    QCOMPARE(legacy_links.count(), 0);
    QVERIFY(f.notifications_consistent);
    QVERIFY(consistent(*f.graph, f.view));
  }

  void replacement_reconnects_once_and_preserves_position()
  {
    Fixture    f;
    const auto a = f.add(), b = f.add(), c = f.add();
    f.editor.connect({a, "output", b, "input"});
    f.editor.connect({b, "output", c, "input"});
    const auto position = f.view.get_graphics_node_by_id(b)->pos();
    f.reset_counts();
    const auto replacement = f.editor.replace_node(b, "Thru");
    QVERIFY(!f.graph->get_node(b));
    QCOMPARE(f.created, std::vector<std::string>{replacement});
    QCOMPARE(f.deleted, std::vector<std::string>{b});
    QCOMPARE(f.updates, 1);
    QCOMPARE(f.computed[replacement], 1);
    QCOMPARE(f.computed[c], 1);
    QCOMPARE(f.view.get_graphics_node_by_id(replacement)->pos(), position);
    QCOMPARE(f.graph->get_links().size(), size_t(2));
    QVERIFY(f.notifications_consistent);
    QVERIFY(consistent(*f.graph, f.view));
  }

  void replacement_disconnects_incompatible_ports_and_updates_old_downstream()
  {
    Fixture    f;
    const auto a = f.add(), b = f.add();
    f.editor.connect({a, "output", b, "input"});
    f.reset_counts();
    const auto replacement = f.editor.replace_node(a, "Debug");
    QCOMPARE(f.updates, 1);
    QCOMPARE(f.computed[b], 1);
    QVERIFY(!f.graph->get_node(b)->get_value_ref<hmap::VirtualArray>("input"));
    QVERIFY(f.graph->get_node(replacement));
    QVERIFY(consistent(*f.graph, f.view));
  }

  void failed_presentation_preserves_original_and_does_not_poison_outer_batch()
  {
    Fixture    f;
    const auto a = f.add(), b = f.add();
    f.editor.connect({a, "output", b, "input"});
    const auto before = f.view.json_to();
    f.reset_counts();
    GraphEditor::Batch outer(f.editor);
    f.editor.request_update({a});
    f.fail_presentation = true;
    QVERIFY_EXCEPTION_THROWN(f.editor.replace_node(a, "Thru"), std::runtime_error);
    f.fail_presentation = false;
    QVERIFY(f.view.json_to() == before);
    QCOMPARE(f.updates, 0);
    QVERIFY(f.created.empty());
    QVERIFY(f.deleted.empty());
    outer.commit();
    QCOMPARE(f.updates, 1);
    QCOMPARE(f.computed[a], 1);
    QCOMPARE(f.computed[b], 1);
    QVERIFY(consistent(*f.graph, f.view));
  }

  void failed_reconnection_rolls_back_the_replacement()
  {
    Fixture    f;
    const auto a = f.add(), b = f.add(), c = f.add();
    f.editor.connect({a, "output", b, "input"});
    f.editor.connect({b, "output", c, "input"});
    const auto before = f.view.json_to();
    f.reset_counts();
    f.fail_reconnection = true;
    QVERIFY_EXCEPTION_THROWN(f.editor.replace_node(b, "Thru"), std::runtime_error);
    f.fail_reconnection = false;
    QVERIFY(f.view.json_to() == before);
    QVERIFY(consistent(*f.graph, f.view));
    QCOMPARE(f.updates, 0);
    QVERIFY(f.created.empty() && f.deleted.empty());
    QCOMPARE(f.edits, 0);
    QVERIFY(!f.editor.replace_node(b, "Thru").empty());
    QCOMPARE(f.updates, 1);
  }

  void insertion_preserves_fanout()
  {
    Fixture    f;
    const auto a = f.add(), b = f.add(), c = f.add();
    f.editor.connect({a, "output", b, "input"});
    f.editor.connect({a, "output", c, "input"});
    f.reset_counts();
    const auto inserted = f.editor.insert_node(a, "Thru", {12, 34});
    QCOMPARE(f.graph->get_links().size(), size_t(3));
    QCOMPARE(f.updates, 1);
    QCOMPARE(f.computed[inserted], 1);
    QCOMPARE(f.computed[b], 1);
    QCOMPARE(f.computed[c], 1);
    QCOMPARE(f.graph->get_node(b)->get_value_ref<hmap::VirtualArray>("input"),
             f.graph->get_node(inserted)->get_value_ref<hmap::VirtualArray>("output"));
    QVERIFY(consistent(*f.graph, f.view));
  }

  void insertion_keeps_branches_it_cannot_reroute()
  {
    Fixture    f;
    const auto a = f.add(), b = f.add();
    f.editor.connect({a, "output", b, "input"});
    f.reset_counts();
    const auto inserted = f.editor.insert_node(a, "Debug", {});
    QCOMPARE(f.graph->get_links().size(), size_t(2));
    QCOMPARE(f.graph->get_node(b)->get_value_ref<hmap::VirtualArray>("input"),
             f.graph->get_node(a)->get_value_ref<hmap::VirtualArray>("output"));
    QVERIFY(f.graph->get_node(inserted)->get_value_ref<hmap::VirtualArray>("input"));
    QCOMPARE(f.updates, 1);
    QVERIFY(consistent(*f.graph, f.view));
  }

  void paste_remaps_ids_and_computes_copies_only()
  {
    Fixture    f;
    const auto a = f.add(), b = f.add();
    f.editor.connect({a, "output", b, "input"});
    auto input = f.copy();
    input["links"][0]["port_out_id"] = "out";
    input["links"][0]["port_in_id"] = "in";
    f.reset_counts();
    const auto pasted = f.editor.import_nodes(input, {20, 40});
    QCOMPARE(f.graph->get_nodes().size(), size_t(4));
    QCOMPARE(f.graph->get_links().size(), size_t(2));
    QCOMPARE(f.updates, 1);
    QCOMPARE(f.computed.size(), size_t(2));
    QVERIFY(!f.computed.contains(a));
    QVERIFY(!f.computed.contains(b));
    const auto from = pasted["links"][0]["node_out_id"].get<std::string>();
    const auto to = pasted["links"][0]["node_in_id"].get<std::string>();
    QVERIFY(from != a && to != b);
    QVERIFY(f.computed.contains(from) && f.computed.contains(to));
    QCOMPARE(pasted["links"][0]["port_out_id"].get<std::string>(), std::string("output"));
    QCOMPARE(pasted["links"][0]["port_in_id"].get<std::string>(), std::string("input"));
    QVERIFY(f.notifications_consistent);
    QVERIFY(consistent(*f.graph, f.view));
  }

  void invalid_paste_rolls_back_created_nodes()
  {
    Fixture    f;
    const auto a = f.add(), b = f.add();
    f.editor.connect({a, "output", b, "input"});
    auto input = f.copy();
    input["links"][0]["port_in_id"] = "nonexistent";
    const auto before = f.view.json_to();
    f.reset_counts();
    QVERIFY_EXCEPTION_THROWN(f.editor.import_nodes(input, {}), std::invalid_argument);
    QCOMPARE(f.graph->get_nodes().size(), size_t(2));
    QVERIFY(f.view.json_to() == before);
    QCOMPARE(f.updates, 0);
    QVERIFY(f.created.empty() && f.deleted.empty());
    QCOMPARE(f.edits, 0);
    f.editor.request_update({a});
    QCOMPARE(f.updates, 1);
    QVERIFY(consistent(*f.graph, f.view));
  }

  void clear_removes_model_nodes_and_boundary_ports()
  {
    auto    manager = std::make_shared<GraphManager>("graphs");
    Fixture f;
    manager->add_graph_node(f.graph, "test");
    f.add("NodeIn");
    f.add("NodeOut");
    QCOMPARE(f.graph->get_nports(), 2);
    f.reset_counts();
    f.editor.clear();
    QVERIFY(f.graph->get_nodes().empty());
    QCOMPARE(f.graph->get_nports(), 0);
    QCOMPARE(f.deleted.size(), size_t(2));
    QCOMPARE(f.updates, 0);
    QVERIFY(f.notifications_consistent);
    QVERIFY(consistent(*f.graph, f.view));
  }

  void graph_manager_links_and_coord_frame_interpolation()
  {
    auto manager = std::make_shared<GraphManager>("graphs");
    auto cfg1 = std::make_shared<GraphConfig>();
    cfg1->set_shape({32, 32});
    auto cfg2 = std::make_shared<GraphConfig>();
    cfg2->set_shape({32, 32});

    auto g1 = std::make_shared<GraphNode>("g1", cfg1);
    auto g2 = std::make_shared<GraphNode>("g2", cfg2);
    manager->add_graph_node(g1, "g1");
    manager->add_graph_node(g2, "g2");

    const std::string c1 = g1->add_node("Constant");
    const std::string out1 = g1->add_node("NodeOut");
    g1->new_link(c1, "output", out1, "value");

    const std::string in2 = g2->add_node("NodeIn");
    const std::string out2 = g2->add_node("NodeOut");
    g2->new_link(in2, "value", out2, "value");

    QCOMPARE(g1->get_nports(), 1);
    QCOMPARE(g2->get_nports(), 2);

    QVERIFY(manager->new_link("g1", "output_0", "g2", "input_0"));
    auto order = manager->get_graph_order();
    QCOMPARE(order.size(), size_t(2));
    QCOMPARE(order[0], std::string("g1"));
    QCOMPARE(order[1], std::string("g2"));

    // Offset g2's CoordFrame so it partially overlaps g1
    g2->set_origin(glm::vec2(0.5f, 0.f));
    g2->set_size(glm::vec2(1.f, 1.f));

    manager->update();

    auto *va2 = g2->get_value_ref<hmap::VirtualArray>("output_0");
    QVERIFY(va2 != nullptr);
    // Inside overlap (x < 0.5 in g2 -> x >= 0.5 in g1) should be non-zero or valid
    QVERIFY(!va2->empty());

    // Serialization round-trip & reload data flow check
    nlohmann::json j = manager->json_to();
    auto           manager2 = std::make_shared<GraphManager>("graphs2");
    manager2->json_from(j);
    QCOMPARE(manager2->get_graph_nodes().size(), size_t(2));
    QCOMPARE(manager2->get_links().size(), size_t(1));

    manager2->update();
    auto *g2_reloaded = manager2->get_graph_ref_by_id("g2");
    QVERIFY(g2_reloaded != nullptr);
    auto *va2_reloaded = g2_reloaded->get_value_ref<hmap::VirtualArray>("output_0");
    QVERIFY(va2_reloaded != nullptr);
    QVERIFY(!va2_reloaded->empty());
    QCOMPARE(va2_reloaded->max(cfg2->cm_cpu), va2->max(cfg2->cm_cpu));
  }

  void computation_failure_does_not_leave_edits_blocked()
  {
    Fixture    f;
    const auto id = f.add();
    f.graph->update_started = []()
    { throw std::runtime_error("Injected update failure"); };
    QVERIFY_EXCEPTION_THROWN(f.editor.request_update({id}), std::runtime_error);
    f.graph->update_started = [&]() { ++f.updates; };
    f.reset_counts();
    f.editor.request_update({id});
    QCOMPARE(f.updates, 1);
    QCOMPARE(f.computed[id], 1);
  }

  void loading_an_existing_model_is_presentation_only_data()
  {
    QTest::addColumn<QString>("target_type");
    QTest::addColumn<QString>("output_port");
    QTest::addColumn<QString>("input_port");
    QTest::newRow("current-port")
        << QString("Thru") << QString("output") << QString("input");
    QTest::newRow("legacy-port") << QString("Thru") << QString("out") << QString("in");
    QTest::newRow("post-process-current-port")
        << QString("PostProcess") << QString("output") << QString("input");
    QTest::newRow("post-process-legacy-port")
        << QString("PostProcess") << QString("output") << QString("in");
  }

  void loading_an_existing_model_is_presentation_only()
  {
    QFETCH(QString, target_type);
    QFETCH(QString, output_port);
    QFETCH(QString, input_port);
    Fixture    f;
    const auto a = f.add(), b = f.add(target_type.toStdString());
    const auto input = f.graph->get_node(b)->get_port_label(0);
    f.editor.connect({a, "output", b, input});
    auto saved = f.view.json_to();
    saved["links"][0]["port_out_id"] = output_port.toStdString();
    saved["links"][0]["port_in_id"] = input_port.toStdString();
    auto model = f.graph->json_to();
    model["links"][0]["port_id_from"] = output_port.toStdString();
    model["links"][0]["port_id_to"] = input_port.toStdString();
    auto loaded = std::make_shared<GraphNode>("loaded", f.config);
    loaded->json_from(model);
    GraphNodeWidget widget(loaded);
    widget.scene()->setParent(&widget);
    QSignalSpy edits(&widget, &GraphNodeWidget::graph_edited);
    QSignalSpy updates(&widget, &GraphNodeWidget::update_started);
    widget.json_from(saved);
    QCOMPARE(edits.count(), 0);
    QCOMPARE(updates.count(), 0);
    QCOMPARE(loaded->get_links().size(), size_t(1));
    QVERIFY(consistent(*loaded, widget));

    const auto saved_model = loaded->json_to();
    const auto saved_widget = widget.json_to();
    QVERIFY(saved_model["links"][0]["port_id_to"] == "input");
    QVERIFY(saved_widget["links"][0]["port_in_id"] == "input");
    auto reloaded = std::make_shared<GraphNode>("reloaded", f.config);
    reloaded->json_from(saved_model);
    GraphNodeWidget reloaded_widget(reloaded);
    reloaded_widget.scene()->setParent(&reloaded_widget);
    reloaded_widget.json_from(saved_widget);
    QCOMPARE(reloaded->get_links().size(), size_t(1));
    QVERIFY(consistent(*reloaded, reloaded_widget));
    reloaded_widget.erase_node(a);
    reloaded_widget.erase_node(b);
    widget.erase_node(a);
    widget.erase_node(b);
  }

  void drag_to_create_is_one_edit_data()
  {
    QTest::addColumn<QString>("port");
    QTest::newRow("from-output") << QString("output");
    QTest::newRow("from-input") << QString("input");
  }

  void drag_to_create_is_one_edit()
  {
    QFETCH(QString, port);
    auto            graph = std::make_shared<GraphNode>("drag", small_config());
    GraphNodeWidget widget(graph);
    widget.scene()->setParent(&widget);
    const auto original = widget.on_new_node_request("Thru", {});
    QSignalSpy updates(&widget, &GraphNodeWidget::update_started);
    QSignalSpy edits(&widget, &GraphNodeWidget::graph_edited);
    QTimer     timeout;
    timeout.setSingleShot(true);
    QObject::connect(
        &timeout,
        &QTimer::timeout,
        [&]()
        {
          if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget()))
            menu->close();
        });
    timeout.start(2000);
    QTimer::singleShot(0,
                       &widget,
                       [&]()
                       {
                         auto *menu = qobject_cast<QMenu *>(
                             QApplication::activePopupWidget());
                         QVERIFY(menu);
                         auto *filter = menu->findChild<QLineEdit *>();
                         QVERIFY(filter);
                         QTest::keyClicks(filter, "Thru");
                         for (auto *action : menu->actions())
                           if (action->text() == "Thru")
                           {
                             menu->setActiveAction(action);
                             QTest::keyClick(menu, Qt::Key_Return);
                             return;
                           }
                         QFAIL("The node menu did not offer Thru");
                       });
    widget.on_connection_dropped(original, port.toStdString(), {});
    timeout.stop();
    QCOMPARE(graph->get_nodes().size(), size_t(2));
    QCOMPARE(graph->get_links().size(), size_t(1));
    QCOMPARE(updates.count(), 1);
    QCOMPARE(edits.count(), 1);
    QVERIFY(consistent(*graph, widget));
    widget.clear_all();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }

  void widget_gestures_and_duplicate_use_the_editor()
  {
    auto            graph = std::make_shared<GraphNode>("widget", small_config());
    GraphNodeWidget widget(graph);
    widget.scene()->setParent(&widget);
    int updates = 0;
    QObject::connect(&widget, &GraphNodeWidget::update_started, [&]() { ++updates; });
    QSignalSpy deleted(&widget, &GraphNodeWidget::node_deleted);
    QSignalSpy edits(&widget, &GraphNodeWidget::graph_edited);
    const auto a = widget.on_new_node_request("Thru", {0, 0});
    const auto b = widget.on_new_node_request("Thru", {400, 0});
    auto      *from = widget.get_graphics_node_by_id(a);
    auto      *to = widget.get_graphics_node_by_id(b);
    updates = 0;
    edits.clear();
    from->connection_started(from, 1);
    from->connection_finished(from, 1, to, 0);
    QCOMPARE(updates, 1);
    QCOMPARE(edits.count(), 1);
    // The widget catches a rejected cyclic drag without changing either side.
    to->connection_started(to, 1);
    to->connection_finished(to, 1, from, 0);
    QCOMPARE(updates, 1);
    QCOMPARE(edits.count(), 1);
    QVERIFY(consistent(*graph, widget));
    widget.deselect_all();
    widget.set_node_as_selected(a);
    updates = 0;
    const auto replacement = widget.on_new_node_request_replace("Thru");
    QVERIFY(!replacement.empty());
    QCOMPARE(deleted.count(), 1);
    QCOMPARE(updates, 1);
    QVERIFY(consistent(*graph, widget));
    updates = 0;
    widget.on_nodes_duplicate_request({replacement, b},
                                      {widget.get_graphics_node_by_id(replacement)->pos(),
                                       widget.get_graphics_node_by_id(b)->pos()});
    QCOMPARE(updates, 1);
    QCOMPARE(graph->get_nodes().size(), size_t(4));
    QVERIFY(consistent(*graph, widget));
    widget.clear_all();
    QVERIFY(graph->get_nodes().empty());
    QVERIFY(consistent(*graph, widget));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }

  void empty_graph_update_emits_finished()
  {
    auto            graph = std::make_shared<GraphNode>("empty", small_config());
    GraphNodeWidget widget(graph);
    widget.scene()->setParent(&widget);
    gnode::GraphWorker worker;
    worker.enabled = []() { return true; };
    worker.post_to_caller = [](std::function<void()> fct) { fct(); };
    graph->set_p_worker(&worker);

    int started = 0;
    int finished = 0;
    QObject::connect(&widget, &GraphNodeWidget::update_started, [&]() { ++started; });
    QObject::connect(&widget, &GraphNodeWidget::update_finished, [&]() { ++finished; });

    widget.on_graph_reload_request();
    QCOMPARE(started, 1);
    QCOMPARE(finished, 1);
  }

  void test_node_inspector()
  {
    auto gm = std::make_shared<GraphManager>("gm_test");
    auto graph1 = std::make_shared<GraphNode>("g1", small_config());
    auto graph2 = std::make_shared<GraphNode>("g2", small_config());

    gm->add_graph_node(graph1, "g1");
    gm->add_graph_node(graph2, "g2");

    graph1->add_node("Constant", "c1");
    graph1->add_node("Thru", "t1");
    graph2->add_node("Constant", "c2");

    NodeInspectorWidget inspector(gm);
    inspector.refresh_content();

    auto *table = inspector.findChild<QTableView *>();
    QVERIFY(table != nullptr);

    auto *proxy = qobject_cast<QSortFilterProxyModel *>(table->model());
    QVERIFY(proxy != nullptr);

    // 3 nodes in total across all graphs
    QCOMPARE(proxy->rowCount(), 3);

    // Filter by text "Thru"
    auto *search_edit = inspector.findChild<QLineEdit *>();
    QVERIFY(search_edit != nullptr);
    search_edit->setText("Thru");
    QCOMPARE(proxy->rowCount(), 1);

    // Clear filter
    search_edit->clear();
    QCOMPARE(proxy->rowCount(), 3);

    // Test editing comment directly in model for node c1
    int c1_row = -1;
    for (int r = 0; r < proxy->rowCount(); ++r)
    {
      if (proxy->data(proxy->index(r, NodeInspectorModel::Column::COL_ID)).toString() ==
          "c1")
      {
        c1_row = r;
        break;
      }
    }
    QVERIFY(c1_row != -1);

    QModelIndex comment_idx = proxy->index(c1_row,
                                           NodeInspectorModel::Column::COL_COMMENT);
    QVERIFY(proxy->flags(comment_idx) & Qt::ItemIsEditable);
    QVERIFY(proxy->setData(comment_idx, "my note", Qt::EditRole));
    QCOMPARE(proxy->data(comment_idx, Qt::DisplayRole).toString(), "my note");

    // Check underlying BaseNode
    BaseNode *c1 = graph1->get_node_ref_by_id<BaseNode>("c1");
    QVERIFY(c1 != nullptr);
    QCOMPARE(c1->get_comment(), "my note");
  }

  void test_flip_node_modes()
  {
    Fixture    f;
    const auto c = f.add("Constant");
    const auto flip_id = f.add("Flip");
    f.editor.connect({c, "output", flip_id, "input"});

    auto *node_c = f.graph->get_node_ref_by_id<BaseNode>(c);
    auto *node_f = f.graph->get_node_ref_by_id<BaseNode>(flip_id);
    QVERIFY(node_c != nullptr);
    QVERIFY(node_f != nullptr);

    // Populate the input array with distinct values across coordinates
    // (0,0)=0, (3,0)=3, (0,3)=12, (3,3)=15
    auto *va_in = node_c->get_value_ref<hmap::VirtualArray>("output");
    QVERIFY(va_in != nullptr);
    const glm::ivec2 shape = f.config->shape;
    hmap::Array      in_arr(shape);
    for (int j = 0; j < shape.y; ++j)
      for (int i = 0; i < shape.x; ++i)
        in_arr(i, j) = static_cast<float>(i + shape.x * j);
    va_in->from_array(in_arr, f.config->cm_cpu);

    auto *va_out = node_f->get_value_ref<hmap::VirtualArray>("output");
    QVERIFY(va_out != nullptr);

    // 1. Identity (no flipping)
    node_f->set_value<bool>("flip_ud", false);
    node_f->set_value<bool>("flip_lr", false);
    node_f->set_value<bool>("transpose", false);
    compute_flip_node(*node_f);
    hmap::Array out_arr = va_out->to_array(f.config->cm_cpu);
    for (int j = 0; j < shape.y; ++j)
      for (int i = 0; i < shape.x; ++i)
        QCOMPARE(out_arr(i, j), in_arr(i, j));

    // 2. Flip LR: x -> shape.x - 1 - x
    node_f->set_value<bool>("flip_lr", true);
    compute_flip_node(*node_f);
    out_arr = va_out->to_array(f.config->cm_cpu);
    for (int j = 0; j < shape.y; ++j)
      for (int i = 0; i < shape.x; ++i)
        QCOMPARE(out_arr(i, j), in_arr(shape.x - 1 - i, j));

    // 3. Flip UD: y -> shape.y - 1 - y
    node_f->set_value<bool>("flip_lr", false);
    node_f->set_value<bool>("flip_ud", true);
    compute_flip_node(*node_f);
    out_arr = va_out->to_array(f.config->cm_cpu);
    for (int j = 0; j < shape.y; ++j)
      for (int i = 0; i < shape.x; ++i)
        QCOMPARE(out_arr(i, j), in_arr(i, shape.y - 1 - j));

    // 4. Flip both LR and UD
    node_f->set_value<bool>("flip_lr", true);
    node_f->set_value<bool>("flip_ud", true);
    compute_flip_node(*node_f);
    out_arr = va_out->to_array(f.config->cm_cpu);
    for (int j = 0; j < shape.y; ++j)
      for (int i = 0; i < shape.x; ++i)
        QCOMPARE(out_arr(i, j), in_arr(shape.x - 1 - i, shape.y - 1 - j));

    // 5. Transpose: (i, j) -> (j, i)
    node_f->set_value<bool>("flip_lr", false);
    node_f->set_value<bool>("flip_ud", false);
    node_f->set_value<bool>("transpose", true);
    compute_flip_node(*node_f);
    out_arr = va_out->to_array(f.config->cm_cpu);
    for (int j = 0; j < shape.y; ++j)
      for (int i = 0; i < shape.x; ++i)
        QCOMPARE(out_arr(i, j), in_arr(j, i));
  }

  void test_flatten_around_points_node()
  {
    Fixture    f;
    const auto c = f.add("Constant");
    const auto cl = f.add("CloudRandom");
    const auto fap_id = f.add("FlattenAroundPoints");
    f.editor.connect({c, "output", fap_id, "input"});
    f.editor.connect({cl, "cloud", fap_id, "cloud"});

    auto *node_c = f.graph->get_node_ref_by_id<BaseNode>(c);
    auto *node_cl = f.graph->get_node_ref_by_id<BaseNode>(cl);
    auto *node_fap = f.graph->get_node_ref_by_id<BaseNode>(fap_id);
    QVERIFY(node_c != nullptr);
    QVERIFY(node_cl != nullptr);
    QVERIFY(node_fap != nullptr);

    auto *va_in = node_c->get_value_ref<hmap::VirtualArray>("output");
    auto *p_cloud = node_cl->get_value_ref<hmap::Cloud>("cloud");
    auto *va_out = node_fap->get_value_ref<hmap::VirtualArray>("output");
    auto *va_mask = node_fap->get_value_ref<hmap::VirtualArray>("mask");
    QVERIFY(va_in != nullptr);
    QVERIFY(p_cloud != nullptr);
    QVERIFY(va_out != nullptr);
    QVERIFY(va_mask != nullptr);

    const glm::ivec2 shape = f.config->shape;
    hmap::Array      in_arr(shape);
    for (int j = 0; j < shape.y; ++j)
      for (int i = 0; i < shape.x; ++i)
        in_arr(i, j) = static_cast<float>(i + j) / static_cast<float>(shape.x + shape.y);
    va_in->from_array(in_arr, f.config->cm_cpu);

    *p_cloud = hmap::Cloud(std::vector<float>{3.f / 7.f},
                           std::vector<float>{3.f / 7.f},
                           std::vector<float>{0.1f});

    // 1. Terrain-aware mode using Cloud values
    node_fap->set_value<bool>("terrain_aware", true);
    node_fap->set_value<bool>("use_cloud_values", true);
    node_fap->set_value<float>("terrain_follow", 0.f);
    node_fap->set_value<float>("radius", 0.5f);
    node_fap->set_value<float>("strength", 1.f);
    compute_flatten_around_points_node(*node_fap);

    hmap::Array out_arr = va_out->to_array(f.config->cm_cpu);
    hmap::Array mask_arr = va_mask->to_array(f.config->cm_cpu);
    QVERIFY(mask_arr.max() > 0.f);
    QVERIFY(out_arr(3, 3) < in_arr(3, 3));

    // 2. Isotropic mode
    node_fap->set_value<bool>("terrain_aware", false);
    compute_flatten_around_points_node(*node_fap);

    out_arr = va_out->to_array(f.config->cm_cpu);
    mask_arr = va_mask->to_array(f.config->cm_cpu);
    QVERIFY(mask_arr.max() > 0.f);
    QVERIFY(out_arr(3, 3) < in_arr(3, 3));
  }

  void test_file_drag_and_drop()
  {
    Fixture         f;
    GraphNodeWidget widget(f.graph);
    QTemporaryDir   tmp_dir;
    QVERIFY(tmp_dir.isValid());

    auto send_drop = [&](const QList<QUrl> &urls, const QPointF &widget_pos)
    {
      QMimeData mime;
      mime.setUrls(urls);
      QDragEnterEvent drag_enter(widget_pos.toPoint(),
                                 Qt::CopyAction,
                                 &mime,
                                 Qt::LeftButton,
                                 Qt::NoModifier);
      QApplication::sendEvent(widget.viewport(), &drag_enter);
      QDropEvent event(widget_pos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
      QApplication::sendEvent(widget.viewport(), &event);
    };

    // 1. Grayscale 1-channel PNG -> ImportHeightmap
    const std::filesystem::path gray_path = std::filesystem::path(
                                                tmp_dir.path().toStdString()) /
                                            "gray.png";
    cv::Mat gray_img(16, 16, CV_8UC1, cv::Scalar(128));
    QVERIFY(cv::imwrite(gray_path.string(), gray_img));

    send_drop({QUrl::fromLocalFile(QString::fromStdString(gray_path.string()))},
              QPointF(50.0, 50.0));
    QCOMPARE(f.graph->get_nodes().size(), size_t(1));
    {
      const std::string id = f.graph->get_nodes().begin()->first;
      auto             *node = f.graph->get_node_ref_by_id<BaseNode>(id);
      QVERIFY(node != nullptr);
      QCOMPARE(node->get_label(), std::string("ImportHeightmap"));
    }

    // 2. RGB image with identical channels (R == G == B) -> ImportHeightmap
    const std::filesystem::path rgb_gray_path = std::filesystem::path(
                                                    tmp_dir.path().toStdString()) /
                                                "rgb_gray.png";
    cv::Mat rgb_gray_img(16, 16, CV_8UC3, cv::Scalar(64, 64, 64));
    QVERIFY(cv::imwrite(rgb_gray_path.string(), rgb_gray_img));

    send_drop({QUrl::fromLocalFile(QString::fromStdString(rgb_gray_path.string()))},
              QPointF(100.0, 100.0));
    QCOMPARE(f.graph->get_nodes().size(), size_t(2));
    {
      int hm_count = 0;
      for (const auto &[id, _] : f.graph->get_nodes())
      {
        auto *n = f.graph->get_node_ref_by_id<BaseNode>(id);
        if (n && n->get_label() == "ImportHeightmap")
          ++hm_count;
      }
      QCOMPARE(hm_count, 2);
    }

    // 3. Colored RGB image (R != G) -> ImportTexture
    const std::filesystem::path color_path = std::filesystem::path(
                                                 tmp_dir.path().toStdString()) /
                                             "color.png";
    cv::Mat color_img(16, 16, CV_8UC3, cv::Scalar(10, 120, 220));
    QVERIFY(cv::imwrite(color_path.string(), color_img));

    send_drop({QUrl::fromLocalFile(QString::fromStdString(color_path.string()))},
              QPointF(150.0, 150.0));
    QCOMPARE(f.graph->get_nodes().size(), size_t(3));
    {
      int tex_count = 0;
      for (const auto &[id, _] : f.graph->get_nodes())
      {
        auto *n = f.graph->get_node_ref_by_id<BaseNode>(id);
        if (n && n->get_label() == "ImportTexture")
          ++tex_count;
      }
      QCOMPARE(tex_count, 1);
    }

    // 4. Valid .hsd file drop -> imports nodes
    const std::filesystem::path hsd_path = std::filesystem::path(
                                               tmp_dir.path().toStdString()) /
                                           "sample.hsd";
    {
      nlohmann::json hsd_json;
      hsd_json["graph_manager"]["graph_nodes"]["graph_0"]["nodes"] = {
          {{"id", "n1"}, {"label", "Constant"}, {"value", 0.5}}};
      hsd_json["graph_tabs_widget"]["graph_node_widgets"]["graph_0"]["nodes"] = {
          {{"id", "n1"},
           {"caption", "Constant"},
           {"scene_position.x", 1000.0},
           {"scene_position.y", 1000.0}}};
      hsd_json["graph_tabs_widget"]["graph_node_widgets"]["graph_0"]
              ["links"] = nlohmann::json::array();
      std::ofstream out(hsd_path);
      out << hsd_json.dump(2);
    }

    send_drop({QUrl::fromLocalFile(QString::fromStdString(hsd_path.string()))},
              QPointF(200.0, 200.0));
    QCOMPARE(f.graph->get_nodes().size(), size_t(4));

    // 5. Unsupported / corrupt / missing files -> gracefully ignored
    const std::filesystem::path txt_path = std::filesystem::path(
                                               tmp_dir.path().toStdString()) /
                                           "notes.txt";
    {
      std::ofstream out(txt_path);
      out << "hello";
    }
    const std::filesystem::path corrupt_png = std::filesystem::path(
                                                  tmp_dir.path().toStdString()) /
                                              "corrupt.png";
    {
      std::ofstream out(corrupt_png);
      out << "not a png";
    }
    const std::filesystem::path corrupt_hsd = std::filesystem::path(
                                                  tmp_dir.path().toStdString()) /
                                              "corrupt.hsd";
    {
      std::ofstream out(corrupt_hsd);
      out << "{broken json";
    }

    send_drop({QUrl::fromLocalFile(QString::fromStdString(txt_path.string())),
               QUrl::fromLocalFile(QString::fromStdString(corrupt_png.string())),
               QUrl::fromLocalFile(QString::fromStdString(corrupt_hsd.string())),
               QUrl::fromLocalFile(tmp_dir.path())},
              QPointF(250.0, 250.0));
    QCOMPARE(f.graph->get_nodes().size(), size_t(4));
  }

  void graph_manager_async_queue_and_downstream_propagation()
  {
    auto old_enabled = gnode::GraphWorker::enabled;
    auto old_poster = gnode::GraphWorker::post_to_caller;
    auto restore = qScopeGuard(
        [&]()
        {
          gnode::GraphWorker::set_enabled(old_enabled);
          gnode::GraphWorker::set_post_to_caller(old_poster);
        });

    gnode::GraphWorker::set_enabled([]() { return true; });
    gnode::GraphWorker::set_post_to_caller(
        [](std::function<void()> fct)
        { QMetaObject::invokeMethod(qApp, std::move(fct), Qt::QueuedConnection); });

    auto manager = std::make_shared<GraphManager>("gm_async");
    auto g1 = std::make_shared<GraphNode>("g1", small_config());
    auto g2 = std::make_shared<GraphNode>("g2", small_config());
    auto g3 = std::make_shared<GraphNode>("g3", small_config());

    manager->add_graph_node(g1, "g1");
    manager->add_graph_node(g2, "g2");
    manager->add_graph_node(g3, "g3");

    const std::string c1 = g1->add_node("Constant");
    const std::string out1 = g1->add_node("NodeOut");
    g1->new_link(c1, "output", out1, "value");

    const std::string in2 = g2->add_node("NodeIn");
    const std::string out2 = g2->add_node("NodeOut");
    g2->new_link(in2, "value", out2, "value");

    const std::string in3 = g3->add_node("NodeIn");
    const std::string out3 = g3->add_node("NodeOut");
    g3->new_link(in3, "value", out3, "value");

    QVERIFY(manager->new_link("g1", "output_0", "g2", "input_0"));
    QVERIFY(manager->new_link("g2", "output_0", "g3", "input_0"));

    std::vector<std::string> finished_order;
    g1->graph_update_finished = [&]() { finished_order.push_back("g1"); };
    g2->graph_update_finished = [&]() { finished_order.push_back("g2"); };
    g3->graph_update_finished = [&]() { finished_order.push_back("g3"); };

    // 1. Full async update runs strictly in topological order g1 -> g2 -> g3
    manager->update();
    QTRY_COMPARE(finished_order.size(), size_t(3));
    QCOMPARE(finished_order[0], std::string("g1"));
    QCOMPARE(finished_order[1], std::string("g2"));
    QCOMPARE(finished_order[2], std::string("g3"));

    // 2. Direct single-graph edit on g1 propagates to g2 -> g3
    finished_order.clear();
    g1->update();
    QTRY_COMPARE(finished_order.size(), size_t(3));
    QCOMPARE(finished_order[0], std::string("g1"));
    QCOMPARE(finished_order[1], std::string("g2"));
    QCOMPARE(finished_order[2], std::string("g3"));

    // 3. Unknown graph ID in update() is ignored without throwing
    finished_order.clear();
    manager->update("does_not_exist");
    QCoreApplication::processEvents();
    QCOMPARE(finished_order.size(), size_t(0));

    // 4. Reseed triggers a single topological global update pass
    finished_order.clear();
    manager->reseed(false);
    QTRY_COMPARE(finished_order.size(), size_t(3));
    QCOMPARE(finished_order[0], std::string("g1"));
    QCOMPARE(finished_order[1], std::string("g2"));
    QCOMPARE(finished_order[2], std::string("g3"));

    // 5. Deserialization keeps graphs in graph_nodes even if missing from graph_order
    nlohmann::json j = manager->json_to();
    j["graph_order"] = nlohmann::json::array({"g1"});
    j["id_count"] = 42;
    auto manager2 = std::make_shared<GraphManager>("gm_reload");
    manager2->json_from(j);
    QCOMPARE(manager2->get_graph_nodes().size(), size_t(3));
    QCOMPARE(manager2->get_id_count(), uint(42));
  }

  void graph_node_boundary_ports_terrain_merge_and_config_resize()
  {
    auto manager = std::make_shared<GraphManager>("gm_boundary");
    auto g = std::make_shared<GraphNode>("g", small_config());
    manager->add_graph_node(g, "g");

    // 1. Adding & removing TerrainMerge cleanly binds & unbinds merge_in_1..4
    const std::string tm_id = g->add_node("TerrainMerge");
    QCOMPARE(g->get_nports(), 4);
    g->remove_node(tm_id);
    QCOMPARE(g->get_nports(), 0);

    // 2. Colliding NodeOut slot names: removing first rebinds surviving OutputBinding
    const std::string c1 = g->add_node("Constant");
    const std::string out_a = g->add_node("NodeOut");
    const std::string out_b = g->add_node("NodeOut");
    g->new_link(c1, "output", out_b, "value");
    QCOMPARE(g->get_nports(), 2);

    g->remove_node(out_a);
    QCOMPARE(g->get_nports(), 1);
    QVERIFY(g->has_port("output_0"));

    // Updating should push out_b's value into output_0 without dangling to out_a
    g->gnode::Graph::update();
    g->push_outputs_to_parent();
    auto *va = g->get_value_ref<hmap::VirtualArray>("output_0");
    QVERIFY(va != nullptr);
    QCOMPARE(va->shape, glm::ivec2(8, 8));

    // 3. change_config_values(..., false) resizes GraphNode's own output ports
    int update_calls = 0;
    g->update_started = [&]() { ++update_calls; };
    GraphConfig new_cfg = *g->get_config_ref();
    new_cfg.set_shape({16, 16});
    g->change_config_values(new_cfg, /*trigger_update=*/false);
    QCOMPARE(update_calls, 0);
    QCOMPARE(g->get_value_ref<hmap::VirtualArray>("output_0")->shape, glm::ivec2(16, 16));
  }

  void graph_manager_widget_links_deletion_and_layout()
  {
    auto old_enabled = gnode::GraphWorker::enabled;
    auto restore = qScopeGuard([&]() { gnode::GraphWorker::set_enabled(old_enabled); });
    gnode::GraphWorker::set_enabled([]() { return false; });

    // Use IDs "b" (upstream) -> "a" (downstream) so alphabetical order differs
    // from topological order, exercising the Sugiyama layout mapping fix.
    auto manager = std::make_shared<GraphManager>("gm_widget");
    auto gb = std::make_shared<GraphNode>("b", small_config());
    auto ga = std::make_shared<GraphNode>("a", small_config());
    manager->add_graph_node(gb, "b");
    manager->add_graph_node(ga, "a");

    const std::string cb = gb->add_node("Constant");
    const std::string out_b = gb->add_node("NodeOut");
    gb->new_link(cb, "output", out_b, "value");

    const std::string in_a = ga->add_node("NodeIn");
    const std::string out_a = ga->add_node("NodeOut");
    ga->new_link(in_a, "value", out_a, "value");

    const std::string in_b = gb->add_node("NodeIn");
    Q_UNUSED(in_b);

    GraphManagerWidget widget(manager);
    auto              *viewer = widget.get_graph_viewer_ref();
    auto              *coord = widget.get_coord_frame_widget_ref();
    QVERIFY(viewer != nullptr);
    QVERIFY(coord != nullptr);

    auto *gn_b = viewer->get_graphics_node_by_id("b");
    auto *gn_a = viewer->get_graphics_node_by_id("a");
    QVERIFY(gn_b != nullptr);
    QVERIFY(gn_a != nullptr);

    // 1. Valid connection b/output_0 -> a/input_0 succeeds in both model and view
    int a_updates = 0;
    ga->update_started = [&]() { ++a_updates; };

    const int out_b_idx = gn_b->get_port_index("output_0");
    const int in_a_idx = gn_a->get_port_index("input_0");
    QVERIFY(out_b_idx >= 0);
    QVERIFY(in_a_idx >= 0);

    gn_b->connection_started(gn_b, out_b_idx);
    gn_b->connection_finished(gn_b, out_b_idx, gn_a, in_a_idx);
    QCOMPARE(manager->get_links().size(), size_t(1));
    QCOMPARE(viewer->get_links().size(), size_t(1));
    QCOMPARE(a_updates, 1);

    // 2. Cyclic connection a/output_0 -> b/input_0 is rejected with ZERO ghost links
    const int out_a_idx = gn_a->get_port_index("output_0");
    const int in_b_idx = gn_b->get_port_index("input_0");
    QVERIFY(out_a_idx >= 0);
    QVERIFY(in_b_idx >= 0);

    gn_a->connection_started(gn_a, out_a_idx);
    gn_a->connection_finished(gn_a, out_a_idx, gn_b, in_b_idx);
    QCOMPARE(manager->get_links().size(), size_t(1));
    QCOMPARE(viewer->get_links().size(), size_t(1));

    // 3. Auto Layout maps Sugiyama points in get_nodes() order: upstream "b" left of "a"
    QPushButton *layout_btn = nullptr;
    for (auto *btn : widget.findChildren<QPushButton *>())
      if (btn->text() == "Auto Layout")
        layout_btn = btn;
    QVERIFY(layout_btn != nullptr);
    Q_EMIT layout_btn->pressed();
    QVERIFY(gn_b->pos().x() < gn_a->pos().x());

    // 4. Deleting one of 2 graphs succeeds, updates model/view/frames, emits signals
    QSignalSpy removed_spy(&widget, &GraphManagerWidget::graph_removed);
    QSignalSpy changed_spy(&widget, &GraphManagerWidget::has_changed);

    widget.delete_graph("b");
    QCOMPARE(manager->get_graph_nodes().size(), size_t(1));
    QCOMPARE(viewer->get_graphics_node_by_id("b"), nullptr);
    QCOMPARE(coord->get_frame_ref("b"), nullptr);
    QCOMPARE(removed_spy.count(), 1);
    QCOMPARE(changed_spy.count(), 1);

    // 5. Deleting the LAST remaining graph is refused
    widget.delete_graph("a");
    QCOMPARE(manager->get_graph_nodes().size(), size_t(1));
    QVERIFY(viewer->get_graphics_node_by_id("a") != nullptr);
    QVERIFY(coord->get_frame_ref("a") != nullptr);
    QCOMPARE(removed_spy.count(), 1);
  }

  void coord_frame_and_preview_layer_correctness()
  {
    auto old_enabled = gnode::GraphWorker::enabled;
    auto restore = qScopeGuard([&]() { gnode::GraphWorker::set_enabled(old_enabled); });
    gnode::GraphWorker::set_enabled([]() { return false; });

    auto manager = std::make_shared<GraphManager>("gm_coord");
    auto g1 = std::make_shared<GraphNode>("g1", small_config());
    auto g2 = std::make_shared<GraphNode>("g2", small_config());
    g1->set_origin(glm::vec2(0.13f, 0.27f)); // non-grid-aligned origin
    g1->set_size(glm::vec2(1.f, 1.f));
    g2->set_origin(glm::vec2(0.f, 0.f));
    g2->set_size(glm::vec2(1.f, 1.f));
    manager->add_graph_node(g1, "g1");
    manager->add_graph_node(g2, "g2");

    g1->add_node("Constant");
    g2->add_node("Constant");

    GraphManagerWidget widget(manager);
    auto              *coord = widget.get_coord_frame_widget_ref();
    QVERIFY(coord != nullptr);

    // 1. Safe null lookup for missing frame ID
    QCOMPARE(coord->get_frame_ref("missing"), nullptr);

    // 2. Non-grid-aligned origin is NOT snapped during construction
    FrameItem *f1 = coord->get_frame_ref("g1");
    QVERIFY(f1 != nullptr);
    QPointF origin_out, size_out;
    float   angle_out = 0.f;
    f1->get_frame_parameter(origin_out, size_out, angle_out);
    QVERIFY(std::abs(origin_out.x() - 0.13) < 1e-4);
    QVERIFY(std::abs(origin_out.y() - 0.27) < 1e-4);

    // 3. Locked frame remains non-movable even after handle state resets
    f1->set_locked(true);
    f1->set_is_rotated(false);
    f1->set_is_resized(false);
    QVERIFY(!(f1->flags() & QGraphicsItem::ItemIsMovable));
    f1->set_locked(false);
    QVERIFY(bool(f1->flags() & QGraphicsItem::ItemIsMovable));

    // 4. json_from does not spuriously emit has_changed
    const nlohmann::json saved = widget.json_to();
    QSignalSpy           changed_spy(&widget, &GraphManagerWidget::has_changed);
    widget.json_from(saved);
    QCoreApplication::processEvents();
    QCOMPARE(changed_spy.count(), 0);

    // 5. on_apply_changes updates only changed graphs and does not double-update
    // even when sync_aspect_ratio_with_coordframe resizes shape
    int g1_updates = 0;
    int g2_updates = 0;
    g1->update_started = [&]() { ++g1_updates; };
    g2->update_started = [&]() { ++g2_updates; };

    FrameItem *f2 = coord->get_frame_ref("g2");
    QVERIFY(f2 != nullptr);
    f2->set_size(QPointF(2.0, 1.0)); // aspect ratio change triggers config resize

    widget.on_apply_changes();
    QCOMPARE(g1_updates, 0);
    QCOMPARE(g2_updates, 1);
  }

  void favorite_nodes_sync_and_persist()
  {
    qRegisterMetaType<std::string>("std::string");

    // restore original favorites even if an assertion fails midway
    const std::vector<std::string> original_favorites =
        HSD_CTX.app_settings.node_editor.favorite_nodes;
    struct RestoreFavorites
    {
      std::vector<std::string> saved;
      ~RestoreFavorites() { apply_favorite_nodes(saved); }
    } restore{original_favorites};

    // start clean
    apply_favorite_nodes({});
    QVERIFY(HSD_CTX.app_settings.node_editor.favorite_nodes.empty());

    const auto inventory = get_node_inventory();
    QVERIFY(inventory.contains("Thru"));
    QVERIFY(inventory.contains("Gain"));

    NodeLibraryWidget  library;
    NodePaletteSidebar palette(inventory,
                               HSD_CTX.node_graph_palette.category_color_map,
                               current_node_palette_palette(),
                               nullptr,
                               HSD_CTX.app_settings.node_editor.favorite_nodes);

    auto *tree = library.findChild<QTreeWidget *>();
    QVERIFY(tree != nullptr);
    QVERIFY(tree->topLevelItemCount() > 1);
    QTreeWidgetItem *fav_root = tree->topLevelItem(0);
    QCOMPARE(fav_root->text(0), QString("Favorite"));
    QCOMPARE(palette.category_names().front(), QString("Favorite"));

    // empty Favorite hint item must not emit a node selection on double-click
    QSignalSpy lib_spy(&library, &NodeLibraryWidget::node_type_selected);
    QCOMPARE(fav_root->childCount(), 1);
    Q_EMIT tree->itemDoubleClicked(fav_root->child(0), 0);
    QCOMPARE(lib_spy.count(), 0);

    // toggle favorite: syncs both NodeLibraryWidget and NodePaletteSidebar, and saves
    QVERIFY(toggle_favorite_node("Thru"));
    QVERIFY(toggle_favorite_node("Gain"));

    QCOMPARE(fav_root->childCount(), 2);
    QCOMPARE(fav_root->child(0)->text(0), QString("Gain"));
    QCOMPARE(fav_root->child(1)->text(0), QString("Thru"));
    QCOMPARE(palette.node_types_at(0), (std::vector<std::string>{"Gain", "Thru"}));

    // double-clicking a favorited node in the tree emits node_type_selected
    Q_EMIT tree->itemDoubleClicked(fav_root->child(1), 0);
    QCOMPARE(lib_spy.count(), 1);
    QCOMPARE(lib_spy.front().front().value<std::string>(), std::string("Thru"));

    // filtering hides non-matching favorites and keeps matching ones
    auto *search = library.findChild<QLineEdit *>();
    QVERIFY(search != nullptr);
    search->setText("Thru");
    QVERIFY(!fav_root->isHidden());
    QVERIFY(fav_root->child(0)->isHidden());
    QVERIFY(!fav_root->child(1)->isHidden());
    search->clear();

    // persistence across sessions: reload settings from disk into a fresh AppContext
    AppContext fresh_ctx;
    fresh_ctx.load_settings();
    QCOMPARE(fresh_ctx.app_settings.node_editor.favorite_nodes,
             (std::vector<std::string>{"Gain", "Thru"}));

    // removing one favorite updates both widgets and persists
    QVERIFY(!toggle_favorite_node("Gain"));
    QCOMPARE(fav_root->childCount(), 1);
    QCOMPARE(fav_root->child(0)->text(0), QString("Thru"));
    QCOMPARE(palette.node_types_at(0), (std::vector<std::string>{"Thru"}));

    AppContext reloaded_ctx;
    reloaded_ctx.load_settings();
    QCOMPARE(reloaded_ctx.app_settings.node_editor.favorite_nodes,
             (std::vector<std::string>{"Thru"}));

    // clean up
    apply_favorite_nodes({});
  }

  void remap_modes_and_inversion()
  {
    auto config = small_config();
    auto graph = std::make_shared<GraphNode>("remap_test", config);

    const std::string src_id = graph->add_node("Constant");
    const std::string remap_id = graph->add_node("Remap");
    graph->new_link(src_id, "output", remap_id, "input");

    auto *src_node = graph->get_node_ref_by_id<BaseNode>(src_id);
    auto *remap_node = graph->get_node_ref_by_id<BaseNode>(remap_id);
    QVERIFY(src_node != nullptr);
    QVERIFY(remap_node != nullptr);

    // populate source output with a known ramp plus two outliers
    hmap::Array input_arr(config->shape);
    for (int j = 0; j < config->shape.y; ++j)
      for (int i = 0; i < config->shape.x; ++i)
        input_arr(i, j) = 10.f + static_cast<float>(i + j);

    input_arr(0, 0) = -50.f;
    input_arr(config->shape.x - 1, config->shape.y - 1) = 120.f;

    auto *p_src_out = src_node->get_value_ref<hmap::VirtualArray>("output");
    QVERIFY(p_src_out != nullptr);
    p_src_out->from_array(input_arr, config->cm_cpu);

    // 1. Standard linear remap to [0.2, 0.8]
    remap_node->set_value<glm::vec2>("remap", {0.2f, 0.8f});
    remap_node->set_value<bool>("inverse", false);
    remap_node->set_value<bool>("clamp_and_normalize", false);
    remap_node->compute();

    auto *p_out = remap_node->get_value_ref<hmap::VirtualArray>("output");
    QVERIFY(p_out != nullptr);
    hmap::Array out_linear = p_out->to_array(config->cm_cpu);

    QVERIFY(std::abs(out_linear(0, 0) - 0.2f) < 1e-4f);
    QVERIFY(std::abs(out_linear(config->shape.x - 1, config->shape.y - 1) - 0.8f) <
            1e-4f);
    QVERIFY(out_linear.min() >= 0.2f - 1e-5f);
    QVERIFY(out_linear.max() <= 0.8f + 1e-5f);

    // 2. Inverted linear remap preserves target range [0.2, 0.8] and flips values
    remap_node->set_value<bool>("inverse", true);
    remap_node->compute();

    hmap::Array out_inv = p_out->to_array(config->cm_cpu);
    QVERIFY(std::abs(out_inv(0, 0) - 0.8f) < 1e-4f);
    QVERIFY(std::abs(out_inv(config->shape.x - 1, config->shape.y - 1) - 0.2f) < 1e-4f);
    for (int j = 0; j < config->shape.y; ++j)
      for (int i = 0; i < config->shape.x; ++i)
        QVERIFY(std::abs((out_linear(i, j) + out_inv(i, j)) - 1.0f) < 1e-4f);

    // 3. Clamp & normalize (smooth transition) followed by min-max remap
    remap_node->set_value<bool>("inverse", false);
    remap_node->set_value<bool>("clamp_and_normalize", true);
    remap_node->set_value<float>("multiplier", 1.5f);
    remap_node->set_value<bool>("smooth_transition", true);
    remap_node->compute();

    hmap::Array out_cn = p_out->to_array(config->cm_cpu);

    hmap::Array expected_cn = input_arr;
    hmap::normalize_and_clip(expected_cn, 1.5f, true, true);
    hmap::remap(expected_cn, 0.2f, 0.8f);

    QVERIFY(std::abs(out_cn.min() - 0.2f) < 1e-4f);
    QVERIFY(std::abs(out_cn.max() - 0.8f) < 1e-4f);
    for (int j = 0; j < config->shape.y; ++j)
      for (int i = 0; i < config->shape.x; ++i)
        QVERIFY(std::abs(out_cn(i, j) - expected_cn(i, j)) < 1e-4f);

    // 4. Clamp & normalize (hard transition + inverse before remap)
    remap_node->set_value<bool>("smooth_transition", false);
    remap_node->set_value<bool>("inverse", true);
    remap_node->compute();

    hmap::Array out_cn_inv = p_out->to_array(config->cm_cpu);

    hmap::Array expected_cn_inv = input_arr;
    hmap::normalize_and_clip(expected_cn_inv, 1.5f, false, true);
    expected_cn_inv = expected_cn_inv.max() - expected_cn_inv;
    hmap::remap(expected_cn_inv, 0.2f, 0.8f);

    QVERIFY(std::abs(out_cn_inv.min() - 0.2f) < 1e-4f);
    QVERIFY(std::abs(out_cn_inv.max() - 0.8f) < 1e-4f);
    for (int j = 0; j < config->shape.y; ++j)
      for (int i = 0; i < config->shape.x; ++i)
        QVERIFY(std::abs(out_cn_inv(i, j) - expected_cn_inv(i, j)) < 1e-4f);

    // 5. Even without outliers (large multiplier), remap ensures full target range
    hmap::Array ramp_arr(config->shape);
    for (int j = 0; j < config->shape.y; ++j)
      for (int i = 0; i < config->shape.x; ++i)
        ramp_arr(i, j) = 10.f + static_cast<float>(i + j);

    p_src_out->from_array(ramp_arr, config->cm_cpu);
    remap_node->set_value<bool>("inverse", false);
    remap_node->set_value<bool>("clamp_and_normalize", true);
    remap_node->set_value<float>("multiplier", 4.0f);
    remap_node->set_value<bool>("smooth_transition", true);
    remap_node->compute();

    hmap::Array out_ramp_cn = p_out->to_array(config->cm_cpu);
    QVERIFY(std::abs(out_ramp_cn.min() - 0.2f) < 1e-4f);
    QVERIFY(std::abs(out_ramp_cn.max() - 0.8f) < 1e-4f);
  }

  void remap_widgets_display_mode_and_ranges()
  {
    auto            config = small_config();
    auto            graph = std::make_shared<GraphNode>("remap_ui_test", config);
    GraphNodeWidget gnw(graph);

    const std::string src_id = graph->add_node("Constant");
    const std::string remap_id = graph->add_node("Remap");

    auto *src_node = graph->get_node_ref_by_id<BaseNode>(src_id);
    auto *remap_node = graph->get_node_ref_by_id<BaseNode>(remap_id);
    QVERIFY(src_node != nullptr);
    QVERIFY(remap_node != nullptr);

    // Create node body widget through the factory
    QWidget *raw_widget = node_widget_factory("Remap", remap_node->get_shared(), &gnw);
    auto    *body_widget = dynamic_cast<RemapNodeWidget *>(raw_widget);
    QVERIFY(body_widget != nullptr);
    std::unique_ptr<QWidget> body_owner(raw_widget);

    QVERIFY(body_widget->sizeHint().height() >
            HSD_CTX.app_settings.node_editor.preview_h);
    QCOMPARE(body_widget->mode_text(), QString("REMAP"));
    QVERIFY(!body_widget->is_inverse_badge_visible());
    QVERIFY(body_widget->input_range_text().contains("—"));
    QVERIFY(body_widget->output_range_text().contains("—"));

    // Connect input with known range [2.0, 6.0] and compute in linear remap [0.0, 1.0]
    graph->new_link(src_id, "output", remap_id, "input");
    hmap::Array input_arr(config->shape);
    for (int j = 0; j < config->shape.y; ++j)
      for (int i = 0; i < config->shape.x; ++i)
        input_arr(i, j) = 2.f + 4.f * static_cast<float>(i) /
                                    static_cast<float>(config->shape.x - 1);

    src_node->get_value_ref<hmap::VirtualArray>("output")->from_array(input_arr,
                                                                      config->cm_cpu);
    remap_node->set_value<glm::vec2>("remap", {0.f, 1.f});
    remap_node->compute();

    body_widget->on_compute_finished();

    QCOMPARE(body_widget->input_range_text(), QString("In  [2.00, 6.00]"));
    QCOMPARE(body_widget->output_range_text(), QString("Out [0.00, 1.00]"));

    // Switch to Clamp & Normalize + Inverse and target range [-0.5, 0.5]
    remap_node->set_value<glm::vec2>("remap", {-0.5f, 0.5f});
    remap_node->set_value<bool>("clamp_and_normalize", true);
    remap_node->set_value<bool>("inverse", true);
    remap_node->set_value<float>("multiplier", 2.0f);
    remap_node->compute();

    body_widget->on_compute_finished();

    QCOMPARE(body_widget->mode_text(), QString("CLAMP+NORM"));
    QVERIFY(body_widget->is_inverse_badge_visible());
  }
};

int main(int argc, char **argv)
{
  // Use the real application context and node factory, but skip main-window and
  // OpenGL viewer creation. Isolate per-user configuration for the test process.
  QTemporaryDir config_dir;
  qputenv("XDG_CONFIG_HOME", config_dir.path().toUtf8());
  qputenv("XDG_CACHE_HOME", config_dir.path().toUtf8());
  qputenv("QT_LOGGING_RULES", HESIOD_QPUTENV_QT_LOGGING_RULES);
  HesiodApplication app(argc, argv, HesiodApplication::StartupMode::ContextOnly);
  GN_STYLE->viewer.add_toolbar = false;
  GraphEditorTest tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "test_graph_editor.moc"

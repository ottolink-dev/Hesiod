/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <cmath>
#include <memory>

#include <QTemporaryDir>
#include <QtTest>

#include "highmap/opencl/gpu_opencl.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/biomes/biome_library_widget.hpp"
#include "hesiod/gui/widgets/biomes/biome_lut_canvas.hpp"
#include "hesiod/gui/widgets/biomes/biome_lut_editor_widget.hpp"
#include "hesiod/gui/widgets/biomes/biome_swatch_preview.hpp"
#include "hesiod/model/biomes/biome_library_manager.hpp"
#include "hesiod/model/biomes/biome_serialization.hpp"
#include "hesiod/model/biomes/virtual_biome_field.hpp"
#include "hesiod/model/graph/graph_node.hpp"
#include "hesiod/model/nodes/node_factory.hpp"

using namespace hesiod;

namespace
{

std::shared_ptr<GraphConfig> make_small_config(glm::ivec2 shape = {64, 64},
                                               glm::ivec2 tiling = {2, 2})
{
  auto cfg = std::make_shared<GraphConfig>();
  cfg->set_shape(shape);
  cfg->set_tiling(tiling);
  cfg->set_overlap(0.25f);
  cfg->storage_mode = hmap::StorageMode::VA_RAM;
  return cfg;
}

} // namespace

class BiomesTest : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void test_library_defaults_and_crud()
  {
    QTemporaryDir temp_dir;
    QVERIFY(temp_dir.isValid());

    auto &mgr = BiomeLibraryManager::get_instance();
    mgr.set_user_directory_override(temp_dir.path().toStdString());

    // bundled defaults loaded
    QVERIFY(mgr.get_biomes().size() >= 4);
    QVERIFY(!mgr.get_lut_presets().empty());
    QVERIFY(!mgr.get_scalars().empty());

    const BiomeRecord *desert = mgr.find_biome("builtin_desert");
    QVERIFY(desert != nullptr);
    QVERIFY(desert->is_bundled);

    // bundled biomes cannot be deleted
    QVERIFY(!mgr.delete_user_biome("builtin_desert"));

    // duplicate and edit user biome
    const std::string dup_id = mgr.duplicate_biome("builtin_desert", "Red Dunes");
    QVERIFY(!dup_id.empty());

    const BiomeRecord *dup = mgr.find_biome(dup_id);
    QVERIFY(dup != nullptr);
    QVERIFY(!dup->is_bundled);
    QCOMPARE(dup->biome.label, std::string("Red Dunes"));

    BiomeRecord edited = *dup;
    edited.biome.colors.base = {0.82f, 0.31f, 0.18f};
    edited.biome.scalars["custom_heat"] = 0.9f;
    mgr.upsert_user_biome(edited);

    // reload from disk and verify persistence
    mgr.reload();
    const BiomeRecord *reloaded = mgr.find_biome(dup_id);
    QVERIFY(reloaded != nullptr);
    QCOMPARE(reloaded->biome.label, std::string("Red Dunes"));
    QVERIFY(std::abs(reloaded->biome.colors.base.r - 0.82f) < 1e-4f);
    QVERIFY(reloaded->biome.scalars.contains("custom_heat"));
    QVERIFY(mgr.find_scalar("custom_heat") != nullptr);

    // LUT template CRUD
    BiomeLutData custom_lut = mgr.get_default_lut();
    custom_lut.id.clear();
    custom_lut.name = "Test Alpine";
    const std::string lut_id = mgr.upsert_user_lut_preset(custom_lut);
    QVERIFY(!lut_id.empty());

    mgr.reload();
    QVERIFY(mgr.find_lut_preset(lut_id) != nullptr);
    QVERIFY(mgr.delete_user_lut_preset(lut_id));
    QVERIFY(mgr.find_lut_preset(lut_id) == nullptr);

    // delete user biome
    QVERIFY(mgr.delete_user_biome(dup_id));
    QVERIFY(mgr.find_biome(dup_id) == nullptr);
  }

  void test_biome_map_softmax_and_delaunay()
  {
    auto cfg = make_small_config({64, 64}, {2, 2});
    auto graph = std::make_shared<GraphNode>("test_biomes", cfg);

    const std::string id_x = graph->add_node("Slope");
    const std::string id_y = graph->add_node("Slope");
    const std::string id_bm = graph->add_node("BiomeMap");

    QVERIFY(!id_x.empty());
    QVERIFY(!id_y.empty());
    QVERIFY(!id_bm.empty());

    graph->new_link(id_x, "output", id_bm, "x");
    graph->new_link(id_y, "output", id_bm, "y");

    auto *p_bm = graph->get_node_ref_by_id<BaseNode>(id_bm);
    QVERIFY(p_bm != nullptr);

    // enable normalize_inputs so raw Slope outputs remap cleanly to [0, 1]
    auto *norm_attr = p_bm->get_meta_group()
                          .current()
                          .find("normalize_inputs")
                          ->try_cast<meta::Attribute<bool>>();
    QVERIFY(norm_attr != nullptr);
    norm_attr->set_value(true);

    // Softmax mode (default)
    graph->update();

    auto *p_bf = p_bm->get_value_ref<VirtualBiomeField>("biome_field");
    auto *p_id = p_bm->get_value_ref<hmap::VirtualArray>("biome_id");
    auto *p_prev = p_bm->get_value_ref<hmap::VirtualTexture>("preview");

    QVERIFY(p_bf != nullptr);
    QVERIFY(!p_bf->empty());
    QVERIFY(!p_bf->biome_labels.empty());
    QVERIFY(!p_bf->scalars.empty());
    QVERIFY(p_id != nullptr);
    QVERIFY(p_prev != nullptr);

    const hmap::Array base_r = p_bf->base.channel(0).to_array(cfg->cm_cpu);
    QCOMPARE(base_r.shape.x, 64);
    QCOMPARE(base_r.shape.y, 64);
    QVERIFY(base_r.max() > 0.0f);

    // Delaunay mode
    auto *mode_attr = p_bm->get_meta_group()
                          .current()
                          .find("mode")
                          ->try_cast<meta::Attribute<int>>();
    auto *pts_attr = p_bm->get_meta_group()
                         .current()
                         .find("control_points_count")
                         ->try_cast<meta::Attribute<int>>();
    QVERIFY(mode_attr != nullptr);
    QVERIFY(pts_attr != nullptr);

    mode_attr->set_value(1);
    pts_attr->set_value(128);

    graph->update(id_bm);

    const hmap::Array del_r = p_bf->base.channel(0).to_array(cfg->cm_cpu);
    QCOMPARE(del_r.shape.x, 64);
    QCOMPARE(del_r.shape.y, 64);
    QVERIFY(del_r.max() > 0.0f);
  }

  void test_terrain_texture_with_biome_field()
  {
    auto cfg = make_small_config({64, 64}, {1, 1});
    auto graph = std::make_shared<GraphNode>("test_biome_tex", cfg);

    const std::string id_z = graph->add_node("Slope");
    const std::string id_y = graph->add_node("Slope");
    const std::string id_bm = graph->add_node("BiomeMap");
    const std::string id_tt = graph->add_node("TerrainTexture");

    graph->new_link(id_z, "output", id_bm, "x");
    graph->new_link(id_y, "output", id_bm, "y");
    graph->new_link(id_z, "output", id_tt, "elevation");
    graph->new_link(id_bm, "biome_field", id_tt, "biome_field");

    // force a vivid magenta biome so output is unmistakably driven by BiomeField
    auto *p_bm = graph->get_node_ref_by_id<BaseNode>(id_bm);
    QVERIFY(p_bm != nullptr);

    BiomeLutData vivid_lut;
    vivid_lut.name = "Vivid Test";
    BiomeLutEntryData entry;
    entry.biome = hmap::Biome("Magenta");
    entry.biome.colors.base = {0.95f, 0.05f, 0.90f};
    entry.biome.colors.dry = {0.95f, 0.05f, 0.90f};
    entry.biome.colors.subsoil = {0.95f, 0.05f, 0.90f};
    entry.biome.colors.sediment = {0.95f, 0.05f, 0.90f};
    entry.biome.colors.cliff = {0.95f, 0.05f, 0.90f};
    entry.biome.colors.ridge = {0.95f, 0.05f, 0.90f};
    entry.biome.colors.cover = {0.95f, 0.05f, 0.90f};
    entry.centroid = {0.5f, 0.5f};
    vivid_lut.entries.push_back(entry);

    p_bm->get_meta_group()
        .current()
        .find("lut_json")
        ->try_cast<meta::Attribute<std::string>>()
        ->set_value(biome_lut_data_to_string(vivid_lut));

    graph->update();

    // verify BiomeField itself carries the magenta biome surface color
    auto *p_bf = p_bm->get_value_ref<VirtualBiomeField>("biome_field");
    QVERIFY(p_bf != nullptr);
    QVERIFY(!p_bf->empty());

    const hmap::Array bf_r = p_bf->base.channel(0).to_array(cfg->cm_cpu);
    const hmap::Array bf_g = p_bf->base.channel(1).to_array(cfg->cm_cpu);
    const hmap::Array bf_b = p_bf->base.channel(2).to_array(cfg->cm_cpu);
    QVERIFY(bf_r.mean() > bf_g.mean() + 0.5f);
    QVERIFY(bf_b.mean() > bf_g.mean() + 0.5f);

    // verify TerrainTexture accepts VirtualBiomeField and produces a valid texture
    auto *p_tt = graph->get_node_ref_by_id<BaseNode>(id_tt);
    QVERIFY(p_tt != nullptr);

    auto *p_tex = p_tt->get_value_ref<hmap::VirtualTexture>("texture");
    QVERIFY(p_tex != nullptr);

    const hmap::Array r = p_tex->channel(0).to_array(cfg->cm_cpu);
    QCOMPARE(r.shape.x, 64);
    QCOMPARE(r.shape.y, 64);
    QVERIFY(r.max() > 0.0f);
  }

  void test_biome_widgets_and_sync()
  {
    auto              cfg = make_small_config({32, 32}, {1, 1});
    auto              graph = std::make_shared<GraphNode>("test_widgets", cfg);
    const std::string id_bm = graph->add_node("BiomeMap");
    auto             *p_bm = graph->get_node_ref_by_id<BaseNode>(id_bm);
    QVERIFY(p_bm != nullptr);
    QVERIFY(BiomeLutEditorWidget::is_needed(*p_bm));

    BiomeLutEditorWidget editor([p_bm]() { return p_bm; });
    editor.sync_from_model();

    BiomeSwatchPreview swatch;
    swatch.set_biome(hmap::Biome("Alpine"));
    QVERIFY(!swatch.sizeHint().isEmpty());

    BiomeLibraryWidget lib_win;
    lib_win.refresh_all();
    QVERIFY(lib_win.windowTitle() == "Biome Library");
  }
};

int main(int argc, char **argv)
{
  QTemporaryDir config_dir;
  qputenv("XDG_CONFIG_HOME", config_dir.path().toUtf8());
  qputenv("XDG_CACHE_HOME", config_dir.path().toUtf8());
  qputenv("QT_LOGGING_RULES", HESIOD_QPUTENV_QT_LOGGING_RULES);
  HesiodApplication app(argc, argv, HesiodApplication::StartupMode::ContextOnly);
  hmap::gpu::init_opencl();
  BiomesTest tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "test_biomes.moc"

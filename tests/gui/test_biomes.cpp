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
#include "hesiod/gui/widgets/biomes/biome_texture_editor_widget.hpp"
#include "hesiod/model/biomes/biome_library_manager.hpp"
#include "hesiod/model/biomes/biome_serialization.hpp"
#include "hesiod/model/biomes/virtual_biome_field.hpp"
#include "hesiod/model/graph/graph_node.hpp"
#include "hesiod/model/nodes/biome_texture_node.hpp"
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
    QVERIFY(p_bf->biome_count() > 0);
    QVERIFY(!p_bf->collect_scalar_keys().empty());
    QVERIFY(p_id != nullptr);
    QVERIFY(p_prev != nullptr);

    const hmap::Array w0 = p_bf->weights[0].to_array(cfg->cm_cpu);
    QCOMPARE(w0.shape.x, 64);
    QCOMPARE(w0.shape.y, 64);

    // verify weights sum to ~1 at sample pixel
    float w_sum = 0.0f;
    for (size_t k = 0; k < p_bf->biome_count(); ++k)
      w_sum += p_bf->weights[k].to_array(cfg->cm_cpu)(32, 32);
    QVERIFY(std::abs(w_sum - 1.0f) < 1e-3f);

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

    const hmap::Array del_w0 = p_bf->weights[0].to_array(cfg->cm_cpu);
    QCOMPARE(del_w0.shape.x, 64);
    QCOMPARE(del_w0.shape.y, 64);

    float del_sum = 0.0f;
    for (size_t k = 0; k < p_bf->biome_count(); ++k)
      del_sum += p_bf->weights[k].to_array(cfg->cm_cpu)(32, 32);
    QVERIFY(std::abs(del_sum - 1.0f) < 1e-2f);
  }

  void test_biome_scalar_and_mask()
  {
    auto cfg = make_small_config({64, 64}, {1, 1});
    auto graph = std::make_shared<GraphNode>("test_biome_scalar_mask", cfg);

    const std::string id_x = graph->add_node("Slope");
    const std::string id_y = graph->add_node("Slope");
    const std::string id_bm = graph->add_node("BiomeMap");
    const std::string id_bs = graph->add_node("BiomeScalar");
    const std::string id_bmask = graph->add_node("BiomeMask");

    graph->new_link(id_x, "output", id_bm, "x");
    graph->new_link(id_y, "output", id_bm, "y");
    graph->new_link(id_bm, "biome_field", id_bs, "biome_field");
    graph->new_link(id_bm, "biome_field", id_bmask, "biome_field");

    auto *p_bm = graph->get_node_ref_by_id<BaseNode>(id_bm);
    auto *p_bs = graph->get_node_ref_by_id<BaseNode>(id_bs);
    auto *p_bmask = graph->get_node_ref_by_id<BaseNode>(id_bmask);
    QVERIFY(p_bm != nullptr);
    QVERIFY(p_bs != nullptr);
    QVERIFY(p_bmask != nullptr);

    BiomeLutData lut;
    lut.name = "Two-Biome Test";

    BiomeLutEntryData e0;
    e0.source_id = "test_a";
    e0.biome = hmap::Biome("Alpha");
    e0.biome.scalars["erodibility"] = 0.2f;
    e0.centroid = {0.1f, 0.5f};

    BiomeLutEntryData e1;
    e1.source_id = "test_b";
    e1.biome = hmap::Biome("Beta");
    e1.biome.scalars["erodibility"] = 0.8f;
    e1.centroid = {0.9f, 0.5f};

    lut.entries = {e0, e1};

    p_bm->get_meta_group()
        .current()
        .find("lut_json")
        ->try_cast<meta::Attribute<std::string>>()
        ->set_value(biome_lut_data_to_string(lut));

    p_bs->get_meta_group()
        .current()
        .find("scalar_key")
        ->try_cast<meta::Attribute<std::string>>()
        ->set_value("erodibility");
    p_bs->get_meta_group()
        .current()
        .find("gain")
        ->try_cast<meta::Attribute<float>>()
        ->set_value(2.0f);

    p_bmask->get_meta_group()
        .current()
        .find("biomes")
        ->try_cast<meta::Attribute<std::string>>()
        ->set_value("Beta");

    graph->update();

    auto *p_scalar_out = p_bs->get_value_ref<hmap::VirtualArray>("output");
    auto *p_mask_out = p_bmask->get_value_ref<hmap::VirtualArray>("mask");
    QVERIFY(p_scalar_out != nullptr);
    QVERIFY(p_mask_out != nullptr);

    const hmap::Array sc = p_scalar_out->to_array(cfg->cm_cpu);
    QVERIFY(sc.min() >= 0.35f);
    QVERIFY(sc.max() <= 1.65f);

    const hmap::Array mk = p_mask_out->to_array(cfg->cm_cpu);
    QVERIFY(mk.min() >= 0.0f);
    QVERIFY(mk.max() <= 1.0f);
    QVERIFY(mk.max() > 0.5f);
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

    // verify BiomeField carries the magenta biome entry and full weight
    auto *p_bf = p_bm->get_value_ref<VirtualBiomeField>("biome_field");
    QVERIFY(p_bf != nullptr);
    QVERIFY(!p_bf->empty());
    QCOMPARE(p_bf->biome_count(), static_cast<size_t>(1));

    const hmap::Array w0 = p_bf->weights[0].to_array(cfg->cm_cpu);
    QVERIFY(std::abs(w0.mean() - 1.0f) < 1e-4f);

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

  void test_biome_texture_modes_and_override_ports()
  {
    auto cfg = make_small_config({64, 64}, {1, 1});
    auto graph = std::make_shared<GraphNode>("test_biome_texture", cfg);

    const std::string id_z = graph->add_node("Slope");
    const std::string id_y = graph->add_node("Slope");
    const std::string id_bm = graph->add_node("BiomeMap");
    const std::string id_bt = graph->add_node("BiomeTexture");

    graph->new_link(id_z, "output", id_bm, "x");
    graph->new_link(id_y, "output", id_bm, "y");
    graph->new_link(id_z, "output", id_bt, "elevation");
    graph->new_link(id_bm, "biome_field", id_bt, "biome_field");

    auto *p_bm = graph->get_node_ref_by_id<BaseNode>(id_bm);
    auto *p_bt = graph->get_node_ref_by_id<BiomeTextureNode>(id_bt);
    QVERIFY(p_bm != nullptr);
    QVERIFY(p_bt != nullptr);
    QVERIFY(BiomeTextureEditorWidget::is_needed(*p_bt));

    BiomeLutData lut;
    lut.name = "Mixed Style Test";

    BiomeLutEntryData e0;
    e0.source_id = "grad_biome";
    e0.biome = hmap::Biome("GradBiome");
    e0.centroid = {0.2f, 0.5f};
    e0.surface.mode = BiomeSurfaceMode::GRADIENT;
    e0.surface.gradient_stops = {{0.0f, {0.1f, 0.2f, 0.8f}}, {1.0f, {0.9f, 0.8f, 0.2f}}};

    BiomeLutEntryData e1;
    e1.source_id = "pal_biome";
    e1.biome = hmap::Biome("PalBiome");
    e1.centroid = {0.8f, 0.5f};
    e1.surface.mode = BiomeSurfaceMode::PALETTE;

    lut.entries = {e0, e1};

    p_bm->get_meta_group()
        .current()
        .find("lut_json")
        ->try_cast<meta::Attribute<std::string>>()
        ->set_value(biome_lut_data_to_string(lut));

    graph->update();

    auto *p_tex = p_bt->get_value_ref<hmap::VirtualTexture>("texture");
    QVERIFY(p_tex != nullptr);
    const hmap::Array r0 = p_tex->channel(0).to_array(cfg->cm_cpu);
    QCOMPARE(r0.shape.x, 64);
    QCOMPARE(r0.shape.y, 64);
    QVERIFY(r0.max() > 0.0f);

    BiomeTextureOverridesData ov;
    ov.overrides["grad_biome"].expose_port = true;

    p_bt->get_meta_group()
        .current()
        .find("overrides_json")
        ->try_cast<meta::Attribute<std::string>>()
        ->set_value(biome_texture_overrides_to_string(ov));
    p_bt->sync_override_ports();

    const std::string port_name = biome_override_port_name("grad_biome");
    QVERIFY(p_bt->has_port(port_name));

    BiomeTextureEditorWidget bt_editor([p_bt]() -> BaseNode * { return p_bt; });
    bt_editor.sync_from_model();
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

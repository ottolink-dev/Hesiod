/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <memory>
#include <string>
#include <typeinfo>

#include <QTemporaryDir>
#include <QtTest>

#include "highmap/geometry/cloud.hpp"
#include "highmap/geometry/path.hpp"
#include "highmap/virtual_array/virtual_array.hpp"
#include "highmap/virtual_array/virtual_texture.hpp"
#include "highmap/world/flora/forest.hpp"
#include "highmap/world/rocks/rock_field.hpp"

#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/gui/widgets/viewers/viewer.hpp"
#include "hesiod/model/nodes/node_factory.hpp"

using namespace hesiod;

namespace
{

ViewerNodeParam make_default_viewer3d_param()
{
  ViewerNodeParam param;

  param.port_ids = {
      {"elevation", ""},
      {"water_depth", ""},
      {"color", ""},
      {"normal_map", ""},
      {"points", ""},
      {"path", ""},
      {"trees", ""},
      {"rocks", ""},
  };

  return param;
}

int find_port_index_by_label(const BaseNode &node, const std::string &label)
{
  for (int k = 0; k < node.get_nports(); ++k)
  {
    if (node.get_port_label(k) == label)
      return k;
  }

  return -1;
}

bool is_compatible_type(const std::string &slot, const std::string &data_type)
{
  if (slot == "elevation" || slot == "water_depth")
    return data_type == typeid(hmap::VirtualArray).name();

  if (slot == "color")
    return data_type == typeid(hmap::VirtualTexture).name() ||
           data_type == typeid(hmap::VirtualArray).name();

  if (slot == "normal_map")
    return data_type == typeid(hmap::VirtualTexture).name();

  if (slot == "points")
    return data_type == typeid(hmap::Cloud).name();

  if (slot == "path")
    return data_type == typeid(hmap::Path).name();

  if (slot == "trees")
    return data_type == typeid(hmap::Forest).name();

  if (slot == "rocks")
    return data_type == typeid(hmap::RockField).name();

  return false;
}

ViewerNodeParam guess_for_node(const std::string &node_type)
{
  auto config = std::make_shared<GraphConfig>();
  config->set_shape({64, 64});
  config->set_tiling({1, 1});
  config->set_overlap(0.f);
  config->storage_mode = hmap::StorageMode::VA_RAM;

  auto node = std::dynamic_pointer_cast<BaseNode>(node_factory(node_type, config));
  if (!node)
    return {};

  ViewerNodeParam param = make_default_viewer3d_param();
  wild_guess_view_param(param, ViewerType::VIEWER3D, *node);
  return param;
}

} // namespace

class WildGuessViewParamTest : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void all_nodes_assign_valid_compatible_ports()
  {
    auto config = std::make_shared<GraphConfig>();
    config->set_shape({64, 64});
    config->set_tiling({1, 1});
    config->set_overlap(0.f);
    config->storage_mode = hmap::StorageMode::VA_RAM;

    const auto inventory = get_node_inventory();
    QVERIFY(!inventory.empty());

    for (const auto &[node_type, category] : inventory)
    {
      Q_UNUSED(category);

      auto node = std::dynamic_pointer_cast<BaseNode>(node_factory(node_type, config));
      QVERIFY2(node != nullptr, qPrintable(QString::fromStdString(node_type)));

      ViewerNodeParam param = make_default_viewer3d_param();
      wild_guess_view_param(param, ViewerType::VIEWER3D, *node);

      for (const auto &[slot, port_label] : param.port_ids)
      {
        if (port_label.empty())
          continue;

        const int port_index = find_port_index_by_label(*node, port_label);
        const auto context = QString::fromStdString(node_type + "." + slot + " -> " +
                                                    port_label);

        QVERIFY2(port_index >= 0, qPrintable("missing port: " + context));
        QVERIFY2(is_compatible_type(slot, node->get_data_type(port_index)),
                 qPrintable("incompatible port type: " + context));

        if (slot == "color" && port_label == "mask")
        {
          QVERIFY2(node->get_port_type(port_index) == gnode::PortType::OUT,
                   qPrintable("color bound to IN mask: " + context));
        }
      }
    }
  }

  void key_nodes_produce_expected_defaults()
  {
    {
      const auto p = guess_for_node("HydraulicStreamLog");
      QCOMPARE(p.port_ids.at("elevation"), std::string("output"));
      QCOMPARE(p.port_ids.at("color"), std::string(""));
    }

    {
      const auto p = guess_for_node("SeedForest");
      QCOMPARE(p.port_ids.at("elevation"), std::string("elevation"));
      QCOMPARE(p.port_ids.at("trees"), std::string("forest"));
    }

    {
      const auto p = guess_for_node("ClimateSimulation");
      QCOMPARE(p.port_ids.at("elevation"), std::string("elevation"));
      QCOMPARE(p.port_ids.at("color"), std::string("temperature"));
    }

    {
      const auto p = guess_for_node("WindSimulation");
      QCOMPARE(p.port_ids.at("elevation"), std::string("elevation"));
      QCOMPARE(p.port_ids.at("color"), std::string("speed"));
    }

    {
      const auto p = guess_for_node("SnowMeltingMap");
      QCOMPARE(p.port_ids.at("elevation"), std::string("elevation"));
      QCOMPARE(p.port_ids.at("color"), std::string("melting_map"));
    }

    {
      const auto p = guess_for_node("ColorAdjust");
      QCOMPARE(p.port_ids.at("elevation"), std::string(""));
      QCOMPARE(p.port_ids.at("color"), std::string("texture_out"));
    }

    {
      const auto p = guess_for_node("SetAlpha");
      QCOMPARE(p.port_ids.at("elevation"), std::string(""));
      QCOMPARE(p.port_ids.at("color"), std::string("texture out"));
    }

    {
      const auto p = guess_for_node("ColorizeSolid");
      QCOMPARE(p.port_ids.at("elevation"), std::string(""));
      QCOMPARE(p.port_ids.at("color"), std::string("texture"));
    }

    {
      const auto p = guess_for_node("HeightmapToRGBA");
      QCOMPARE(p.port_ids.at("elevation"), std::string(""));
      QCOMPARE(p.port_ids.at("color"), std::string("RGBA"));
    }

    {
      const auto p = guess_for_node("SelectMultiband3");
      QCOMPARE(p.port_ids.at("elevation"), std::string("input"));
      QCOMPARE(p.port_ids.at("color"), std::string("mid"));
    }

    {
      const auto p = guess_for_node("SelectTransitions");
      QCOMPARE(p.port_ids.at("elevation"), std::string("blend"));
      QCOMPARE(p.port_ids.at("color"), std::string("output"));
    }

    {
      const auto p = guess_for_node("WaterElevationFromDepth");
      QCOMPARE(p.port_ids.at("elevation"), std::string("elevation"));
      QCOMPARE(p.port_ids.at("water_depth"), std::string("water_depth"));
    }

    {
      const auto p = guess_for_node("WaterDepthDryOut");
      QCOMPARE(p.port_ids.at("elevation"), std::string("water_depth"));
      QCOMPARE(p.port_ids.at("water_depth"), std::string(""));
    }

    {
      const auto p = guess_for_node("MergeWaterDepths");
      QCOMPARE(p.port_ids.at("elevation"), std::string("water_depth"));
      QCOMPARE(p.port_ids.at("water_depth"), std::string(""));
    }

    {
      const auto p = guess_for_node("Preview");
      QCOMPARE(p.port_ids.at("elevation"), std::string("elevation"));
      QCOMPARE(p.port_ids.at("water_depth"), std::string("water_depth"));
      QCOMPARE(p.port_ids.at("color"), std::string("texture"));
      QCOMPARE(p.port_ids.at("normal_map"), std::string("normal map"));
      QCOMPARE(p.port_ids.at("points"), std::string("cloud"));
      QCOMPARE(p.port_ids.at("path"), std::string("path"));
      QCOMPARE(p.port_ids.at("trees"), std::string("forest"));
      QCOMPARE(p.port_ids.at("rocks"), std::string("rocks"));
    }
  }
};

int main(int argc, char **argv)
{
  QTemporaryDir config_dir;
  qputenv("XDG_CONFIG_HOME", config_dir.path().toUtf8());
  qputenv("XDG_CACHE_HOME", config_dir.path().toUtf8());
  qputenv("QT_LOGGING_RULES", HESIOD_QPUTENV_QT_LOGGING_RULES);
  HesiodApplication      app(argc, argv, HesiodApplication::StartupMode::ContextOnly);
  WildGuessViewParamTest tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "test_wild_guess_view_param.moc"

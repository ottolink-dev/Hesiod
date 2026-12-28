/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <typeinfo>
#include <unordered_map>

#include "highmap/geometry/cloud.hpp"
#include "highmap/geometry/path.hpp"
#include "highmap/virtual_array/virtual_texture.hpp"
#include "highmap/world/flora/forest.hpp"
#include "highmap/world/rocks/rock_field.hpp"

#include "hesiod/gui/widgets/viewers/viewer.hpp"
#include "hesiod/logger.hpp"

namespace hesiod
{

namespace
{

bool is_excluded_label(const std::string              &name,
                       const std::vector<std::string> &exclude_names)
{
  return std::find(exclude_names.begin(), exclude_names.end(), name) !=
         exclude_names.end();
}

std::string find_port_of_direction(const BaseNode                 &node,
                                   const std::type_info           &type,
                                   gnode::PortType                 port_type,
                                   const std::vector<std::string> &exclude_names)
{
  for (int k = 0; k < node.get_nports(); ++k)
  {
    if (node.get_data_type(k) != type.name())
      continue;

    if (node.get_port_type(k) != port_type)
      continue;

    const std::string port_label = node.get_port_label(k);

    if (!is_excluded_label(port_label, exclude_names))
      return port_label;
  }

  return {};
}

std::string find_preferred_port_of_direction(
    const BaseNode                 &node,
    const std::type_info           &type,
    gnode::PortType                 port_type,
    const std::vector<std::string> &preferred_labels)
{
  for (const std::string &label : preferred_labels)
  {
    for (int k = 0; k < node.get_nports(); ++k)
    {
      if (node.get_port_label(k) == label && node.get_data_type(k) == type.name() &&
          node.get_port_type(k) == port_type)
      {
        return label;
      }
    }
  }

  return {};
}

std::string helper_get_preferred_port_inout(const BaseNode                 &node,
                                            const std::type_info           &type,
                                            const std::vector<std::string> &exclude_names)
{
  std::string value = find_port_of_direction(node,
                                             type,
                                             gnode::PortType::OUT,
                                             exclude_names);

  if (value.empty())
  {
    value = find_port_of_direction(node, type, gnode::PortType::IN, exclude_names);
  }

  return value;
}

std::string helper_get_preferred_port_label(
    const BaseNode                 &node,
    const std::type_info           &type,
    const std::vector<std::string> &preferred_labels)
{
  std::string value = find_preferred_port_of_direction(node,
                                                       type,
                                                       gnode::PortType::OUT,
                                                       preferred_labels);

  if (value.empty())
  {
    value = find_preferred_port_of_direction(node,
                                             type,
                                             gnode::PortType::IN,
                                             preferred_labels);
  }

  return value;
}

bool is_compatible_port_type(const std::string &slot, const std::string &data_type)
{
  if (slot == "elevation" || slot == "water_depth")
    return data_type == typeid(hmap::VirtualArray).name();

  if (slot == "color")
  {
    return data_type == typeid(hmap::VirtualTexture).name() ||
           data_type == typeid(hmap::VirtualArray).name();
  }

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

bool node_has_compatible_port(const BaseNode    &node,
                              const std::string &slot,
                              const std::string &port_label)
{
  for (int k = 0; k < node.get_nports(); ++k)
  {
    if (node.get_port_label(k) == port_label &&
        is_compatible_port_type(slot, node.get_data_type(k)))
      return true;
  }

  return false;
}

void apply_view_param_overrides(ViewerNodeParam &view_param, const BaseNode &node)
{
  using PortOverrides = std::map<std::string, std::string>;

  static const std::unordered_map<std::string, PortOverrides> overrides = {
      {"ClimateSimulation", {{"color", "temperature"}}},
      {"WindSimulation", {{"color", "speed"}}},
      {"SnowMeltingMap", {{"color", "melting_map"}}},
      {"WaterElevationFromDepth", {{"elevation", "elevation"}}},
      {"WaterDepthDryOut", {{"elevation", "water_depth"}, {"water_depth", ""}}},
      {"MergeWaterDepths", {{"elevation", "water_depth"}, {"water_depth", ""}}},
      {"SelectMultiband3", {{"color", "mid"}}},
      {"SelectTransitions", {{"elevation", "blend"}}},
      {"ColorizeSolid", {{"elevation", ""}}},
      {"SetAlpha", {{"elevation", ""}}},
      {"HeightmapToRGBA", {{"elevation", ""}}},
  };

  const std::string node_type = node.get_node_type();
  const auto        it = overrides.find(node_type);

  if (it == overrides.end())
    return;

  for (const auto &[slot, port_label] : it->second)
  {
    if (!view_param.port_ids.contains(slot))
      continue;

    if (port_label.empty() || node_has_compatible_port(node, slot, port_label))
    {
      view_param.port_ids[slot] = port_label;
    }
    else
    {
      Logger::log()->warn("wild_guess_view_param: override port '{}' for slot '{}' "
                          "not found or incompatible on node type '{}'",
                          port_label,
                          slot,
                          node_type);
    }
  }
}

} // namespace

void wild_guess_view_param(ViewerNodeParam &view_param,
                           const ViewerType & /* viewer_type */,
                           const BaseNode &node)
{
  static const std::vector<std::string> normal_map_labels = {"normal map",
                                                             "normal map details",
                                                             "normal map base",
                                                             "normal map detail"};

  static const std::vector<std::string> non_elevation_labels = {"water_depth",
                                                                "mask",
                                                                "alpha",
                                                                "density",
                                                                "dx",
                                                                "dy",
                                                                "u",
                                                                "v",
                                                                "R",
                                                                "G",
                                                                "B",
                                                                "A"};

  std::string cat = node.get_category();

  for (auto &[key, value] : view_param.port_ids)
  {
    if (key == "elevation")
    {
      if (cat.find("Selector") != std::string::npos)
      {
        value = find_preferred_port_of_direction(node,
                                                 typeid(hmap::VirtualArray),
                                                 gnode::PortType::IN,
                                                 {"input", "blend", "input 1"});

        if (value.empty())
        {
          value = find_port_of_direction(node,
                                         typeid(hmap::VirtualArray),
                                         gnode::PortType::IN,
                                         {});
        }

        continue;
      }

      value = find_preferred_port_of_direction(
          node,
          typeid(hmap::VirtualArray),
          gnode::PortType::OUT,
          {"output", "elevation", "heightmap", "out"});

      if (value.empty())
      {
        value = find_preferred_port_of_direction(
            node,
            typeid(hmap::VirtualArray),
            gnode::PortType::IN,
            {"elevation", "heightmap", "input", "elevation_in", "input 1"});
      }

      if (value.empty())
      {
        value = helper_get_preferred_port_inout(node,
                                                typeid(hmap::VirtualArray),
                                                non_elevation_labels);
      }
    }

    if (key == "water_depth")
    {
      value = helper_get_preferred_port_label(node,
                                              typeid(hmap::VirtualArray),
                                              {"water_depth"});
    }

    if (key == "color")
    {
      if (cat.find("Selector") != std::string::npos)
      {
        value = find_preferred_port_of_direction(node,
                                                 typeid(hmap::VirtualArray),
                                                 gnode::PortType::OUT,
                                                 {"output"});

        if (value.empty())
        {
          value = find_port_of_direction(node,
                                         typeid(hmap::VirtualArray),
                                         gnode::PortType::OUT,
                                         {});
        }

        continue;
      }

      // try textures first, preferring outputs and skipping normal maps
      value = helper_get_preferred_port_inout(node,
                                              typeid(hmap::VirtualTexture),
                                              normal_map_labels);

      // fallback to output mask only
      if (value.empty())
      {
        value = find_preferred_port_of_direction(node,
                                                 typeid(hmap::VirtualArray),
                                                 gnode::PortType::OUT,
                                                 {"mask"});
      }
    }

    if (key == "normal_map")
    {
      value = helper_get_preferred_port_label(node,
                                              typeid(hmap::VirtualTexture),
                                              {"normal map", "normal map details"});
    }

    if (key == "points")
    {
      value = helper_get_preferred_port_inout(node, typeid(hmap::Cloud), {});
    }

    if (key == "path")
    {
      value = helper_get_preferred_port_inout(node, typeid(hmap::Path), {});
    }

    if (key == "trees")
    {
      value = helper_get_preferred_port_label(node, typeid(hmap::Forest), {"forest"});

      if (value.empty())
        value = helper_get_preferred_port_inout(node, typeid(hmap::Forest), {});
    }

    if (key == "rocks")
    {
      value = helper_get_preferred_port_label(node,
                                              typeid(hmap::RockField),
                                              {"rock_field", "rocks"});

      if (value.empty())
        value = helper_get_preferred_port_inout(node, typeid(hmap::RockField), {});
    }
  }

  apply_view_param_overrides(view_param, node);
}

} // namespace hesiod

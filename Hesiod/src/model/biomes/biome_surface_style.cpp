/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>

#include "hesiod/model/biomes/biome_surface_style.hpp"

namespace hesiod
{

namespace
{

nlohmann::json vec3_to_json_arr(const glm::vec3 &v)
{
  return nlohmann::json::array({v.x, v.y, v.z});
}

void vec3_from_json_arr(const nlohmann::json &j, glm::vec3 &v)
{
  if (!j.is_array() || j.size() < 3)
    return;

  v.x = std::clamp(j[0].get<float>(), 0.0f, 2.0f);
  v.y = std::clamp(j[1].get<float>(), 0.0f, 2.0f);
  v.z = std::clamp(j[2].get<float>(), 0.0f, 2.0f);
}

} // namespace

std::vector<BiomeGradientStop> make_default_gradient_stops(const hmap::BiomeColors &c)
{
  return {
      {0.00f, c.subsoil},
      {0.35f, c.base},
      {0.65f, c.dry},
      {0.85f, c.cliff},
      {1.00f, c.cover},
  };
}

const char *biome_surface_mode_to_string(BiomeSurfaceMode mode)
{
  switch (mode)
  {
  case BiomeSurfaceMode::GRADIENT:
    return "gradient";
  case BiomeSurfaceMode::TEXTURE:
    return "texture";
  default:
    return "palette";
  }
}

BiomeSurfaceMode biome_surface_mode_from_string(const std::string &str)
{
  if (str == "gradient")
    return BiomeSurfaceMode::GRADIENT;
  if (str == "texture")
    return BiomeSurfaceMode::TEXTURE;
  return BiomeSurfaceMode::PALETTE;
}

const char *biome_gradient_driver_to_string(BiomeGradientDriver driver)
{
  switch (driver)
  {
  case BiomeGradientDriver::SLOPE:
    return "slope";
  case BiomeGradientDriver::CUSTOM:
    return "custom";
  default:
    return "elevation";
  }
}

BiomeGradientDriver biome_gradient_driver_from_string(const std::string &str)
{
  if (str == "slope")
    return BiomeGradientDriver::SLOPE;
  if (str == "custom")
    return BiomeGradientDriver::CUSTOM;
  return BiomeGradientDriver::ELEVATION;
}

const char *biome_texture_mapping_to_string(BiomeTextureMapping mapping)
{
  switch (mapping)
  {
  case BiomeTextureMapping::STRETCH:
    return "stretch";
  case BiomeTextureMapping::QUILT:
    return "quilt";
  default:
    return "tile";
  }
}

BiomeTextureMapping biome_texture_mapping_from_string(const std::string &str)
{
  if (str == "stretch")
    return BiomeTextureMapping::STRETCH;
  if (str == "quilt")
    return BiomeTextureMapping::QUILT;
  return BiomeTextureMapping::TILE;
}

nlohmann::json biome_surface_style_to_json(const BiomeSurfaceStyle &style)
{
  nlohmann::json stops_json = nlohmann::json::array();
  for (const auto &s : style.gradient_stops)
  {
    stops_json.push_back({
        {"pos", s.position},
        {"color", vec3_to_json_arr(s.color)},
    });
  }

  return nlohmann::json{
      {"mode", biome_surface_mode_to_string(style.mode)},
      {"gradient_preset", style.gradient_preset},
      {"gradient_stops", stops_json},
      {"gradient_driver", biome_gradient_driver_to_string(style.gradient_driver)},
      {"gradient_reverse", style.gradient_reverse},
      {"gradient_noise_jitter", style.gradient_noise_jitter},
      {"image_path", style.image_path},
      {"texture_mapping", biome_texture_mapping_to_string(style.texture_mapping)},
      {"uv_scale", style.uv_scale},
      {"rotation_deg", style.rotation_deg},
      {"tint", vec3_to_json_arr(style.tint)},
      {"blend_height_bias", style.blend_height_bias},
  };
}

void biome_surface_style_from_json(const nlohmann::json &j, BiomeSurfaceStyle &style)
{
  if (!j.is_object())
    return;

  if (j.contains("mode") && j["mode"].is_string())
    style.mode = biome_surface_mode_from_string(j["mode"].get<std::string>());

  if (j.contains("gradient_preset") && j["gradient_preset"].is_string())
    style.gradient_preset = j["gradient_preset"].get<std::string>();

  if (j.contains("gradient_stops") && j["gradient_stops"].is_array())
  {
    style.gradient_stops.clear();
    for (const auto &sj : j["gradient_stops"])
    {
      if (!sj.is_object())
        continue;
      BiomeGradientStop stop;
      if (sj.contains("pos") && sj["pos"].is_number())
        stop.position = std::clamp(sj["pos"].get<float>(), 0.0f, 1.0f);
      if (sj.contains("color"))
        vec3_from_json_arr(sj["color"], stop.color);
      style.gradient_stops.push_back(stop);
    }
  }

  if (j.contains("gradient_driver") && j["gradient_driver"].is_string())
    style.gradient_driver = biome_gradient_driver_from_string(
        j["gradient_driver"].get<std::string>());

  if (j.contains("gradient_reverse") && j["gradient_reverse"].is_boolean())
    style.gradient_reverse = j["gradient_reverse"].get<bool>();

  if (j.contains("gradient_noise_jitter") && j["gradient_noise_jitter"].is_number())
    style.gradient_noise_jitter = j["gradient_noise_jitter"].get<float>();

  if (j.contains("image_path") && j["image_path"].is_string())
    style.image_path = j["image_path"].get<std::string>();

  if (j.contains("texture_mapping") && j["texture_mapping"].is_string())
    style.texture_mapping = biome_texture_mapping_from_string(
        j["texture_mapping"].get<std::string>());

  if (j.contains("uv_scale") && j["uv_scale"].is_number())
    style.uv_scale = std::max(0.01f, j["uv_scale"].get<float>());

  if (j.contains("rotation_deg") && j["rotation_deg"].is_number())
    style.rotation_deg = j["rotation_deg"].get<float>();

  if (j.contains("tint"))
    vec3_from_json_arr(j["tint"], style.tint);

  if (j.contains("blend_height_bias") && j["blend_height_bias"].is_number())
    style.blend_height_bias = j["blend_height_bias"].get<float>();
}

} // namespace hesiod

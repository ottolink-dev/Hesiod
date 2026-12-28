/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <functional>
#include <string>
#include <unordered_map>

#include <nlohmann/json.hpp>

#include "hesiod/model/biomes/biome_surface_style.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

/**
 * @struct BiomeTextureOverride
 * @brief Per-biome local override and external port toggle stored on a
 * BiomeTextureNode.
 */
struct BiomeTextureOverride
{
  bool              use_override = false;
  bool              expose_port = false;
  BiomeSurfaceStyle surface;
};

/**
 * @struct BiomeTextureOverridesData
 * @brief Serializable override map + solo state for BiomeTextureNode.
 */
struct BiomeTextureOverridesData
{
  std::unordered_map<std::string, BiomeTextureOverride> overrides;
  std::string                                           solo_biome_id = "";
};

std::string biome_texture_overrides_to_string(const BiomeTextureOverridesData &data);
BiomeTextureOverridesData biome_texture_overrides_from_string(const std::string &str);
std::string               biome_override_port_name(const std::string &biome_id);

/**
 * @class BiomeTextureNode
 * @brief Unified multi-biome texture compositor supporting per-biome Gradient,
 * PNG Texture, Terrain Palette, and dynamically exposed VirtualTexture override
 * input ports.
 */
class BiomeTextureNode : public BaseNode
{
public:
  BiomeTextureNode(const std::string &label, std::weak_ptr<GraphConfig> config);

  void on_settings_changed() override;
  void json_from(nlohmann::json const &json) override;
  void sync_override_ports();

  std::function<void()> ports_updated;
};

void setup_biome_texture_node(BaseNode &node);
void compute_biome_texture_node(BaseNode &node);

} // namespace hesiod

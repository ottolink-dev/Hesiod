/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "highmap/range.hpp"
#include "highmap/world/biome/biome_field.hpp"
#include "highmap/world/biome/biome_lut.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/biomes/biome_library_manager.hpp"
#include "hesiod/model/biomes/biome_serialization.hpp"
#include "hesiod/model/biomes/virtual_biome_field.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_X           = "x";
constexpr const char *P_Y           = "y";
constexpr const char *P_BIOME_FIELD = "biome_field";
constexpr const char *P_BIOME_ID    = "biome_id";
constexpr const char *P_PREVIEW     = "preview";

constexpr const char *A_LUT_JSON               = "lut_json";
constexpr const char *A_MODE                   = "mode";
constexpr const char *A_TEMPERATURE            = "temperature";
constexpr const char *A_NORMALIZE_INPUTS       = "normalize_inputs";
constexpr const char *A_PREVIEW_MODE           = "preview_mode";
constexpr const char *A_CONTROL_POINTS_COUNT   = "control_points_count";
constexpr const char *A_SEED                   = "seed";
constexpr const char *A_SEED_RATIO             = "seed_ratio";
constexpr const char *A_MAX_ITERATIONS         = "max_iterations";
constexpr const char *A_SEED_RANDOM_PROBA      = "seed_random_proba";
constexpr const char *A_PROPAGATE_RANDOM_PROBA = "propagate_random_proba";

namespace
{

enum BiomeEvalMode : int
{
  BEM_SOFTMAX  = 0,
  BEM_DELAUNAY = 1,
};

enum BiomePreviewMode : int
{
  BPM_ID_COLORS   = 0,
  BPM_BASE_COLORS = 1,
};

const std::map<std::string, int> biome_eval_mode_map = {
    {"Softmax", BEM_SOFTMAX},
    {"Delaunay", BEM_DELAUNAY},
};

const std::map<std::string, int> biome_preview_mode_map = {
    {"Biome ID Colors", BPM_ID_COLORS},
    {"Base Surface Colors", BPM_BASE_COLORS},
};

constexpr const char *PREVIEW_SCALAR_R = "__hsd_preview_r";
constexpr const char *PREVIEW_SCALAR_G = "__hsd_preview_g";
constexpr const char *PREVIEW_SCALAR_B = "__hsd_preview_b";

} // namespace

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_biome_map_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_X);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_Y);
  node.add_port<VirtualBiomeField>(gnode::PortType::OUT, P_BIOME_FIELD, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_BIOME_ID, CONFIG(node));
  node.add_port<hmap::VirtualTexture>(gnode::PortType::OUT, P_PREVIEW, CONFIG_TEX(node));

  // --- Attributes

  const BiomeLutData default_lut = BiomeLibraryManager::get_instance().get_default_lut();
  const std::string  default_lut_json = biome_lut_data_to_string(default_lut);

  // clang-format off
  node.set_current_category("Biome LUT");
  add_string(node, A_LUT_JSON, "LUT Data", default_lut_json, false);

  node.set_current_category("Evaluation");
  add_enum(node, A_MODE, "Mode", biome_eval_mode_map, "Softmax");
  add_float(node, A_TEMPERATURE, "Transition Softness", 0.08f, 0.005f, 0.5f, "{:.3f}");
  add_bool(node, A_NORMALIZE_INPUTS, "Normalize Inputs", false);
  add_enum(node, A_PREVIEW_MODE, "Preview Mode", biome_preview_mode_map, "Biome ID Colors");

  node.set_current_category("Delaunay Propagation");
  add_int(node, A_CONTROL_POINTS_COUNT, "Control Points", 4096, 64, 100000);
  add_seed(node, A_SEED, "Seed");
  add_float(node, A_SEED_RATIO, "Seed Ratio", 0.05f, 0.001f, 1.0f, "{:.3f}");
  add_int(node, A_MAX_ITERATIONS, "Max Iterations", 0, 0, 500);
  add_float(node, A_SEED_RANDOM_PROBA, "Seed Randomness", 0.0f, 0.0f, 1.0f);
  add_float(node, A_PROPAGATE_RANDOM_PROBA, "Propagation Randomness", 0.1f, 0.0f, 1.0f);
  // clang-format on
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_biome_map_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_x       = node.get_value_ref<hmap::VirtualArray>(P_X);
  const auto *p_y       = node.get_value_ref<hmap::VirtualArray>(P_Y);
  auto       *p_bf      = node.get_value_ref<VirtualBiomeField>(P_BIOME_FIELD);
  auto       *p_id      = node.get_value_ref<hmap::VirtualArray>(P_BIOME_ID);
  auto       *p_preview = node.get_value_ref<hmap::VirtualTexture>(P_PREVIEW);

  if (!p_x || !p_y || !p_bf || !p_id || !p_preview)
    return;

  // --- Parse LUT

  BiomeLutData lut_data = biome_lut_data_from_string(node.val<std::string>(A_LUT_JSON));
  if (lut_data.entries.empty())
    lut_data = BiomeLibraryManager::get_instance().get_default_lut();

  if (lut_data.entries.empty())
    return;

  // --- Parameters

  const auto  mode                   = node.val_enum<BiomeEvalMode>(A_MODE);
  const float temperature            = std::max(0.001f, node.val<float>(A_TEMPERATURE));
  const bool  normalize_inputs       = node.val<bool>(A_NORMALIZE_INPUTS);
  const auto  preview_mode           = node.val_enum<BiomePreviewMode>(A_PREVIEW_MODE);
  const int   control_points_count   = std::max(1, node.val<int>(A_CONTROL_POINTS_COUNT));
  const auto  seed                   = static_cast<std::uint32_t>(node.val<int>(A_SEED));
  const float seed_ratio             = node.val<float>(A_SEED_RATIO);
  const int   max_iterations         = std::max(0, node.val<int>(A_MAX_ITERATIONS));
  const float seed_random_proba      = node.val<float>(A_SEED_RANDOM_PROBA);
  const float propagate_random_proba = node.val<float>(A_PROPAGATE_RANDOM_PROBA);

  // --- Build HighMap LUT (inject temporary preview RGB scalars for ID preview)

  hmap::BiomeLUT           lut(2);
  std::set<std::string>    scalar_key_set;
  std::vector<std::string> biome_labels;
  biome_labels.reserve(lut_data.entries.size());

  for (const auto &entry : lut_data.entries)
  {
    hmap::Biome biome_copy = entry.biome;
    biome_labels.push_back(biome_copy.label);

    for (const auto &[k, _] : biome_copy.scalars)
      scalar_key_set.insert(k);

    if (preview_mode == BPM_ID_COLORS)
    {
      const glm::vec3 dc                   = get_entry_display_color(entry);
      biome_copy.scalars[PREVIEW_SCALAR_R] = dc.r;
      biome_copy.scalars[PREVIEW_SCALAR_G] = dc.g;
      biome_copy.scalars[PREVIEW_SCALAR_B] = dc.b;
    }

    lut.add(biome_copy,
            entry.centroid.x,
            entry.centroid.y,
            std::max(entry.weight, 1e-4f));
  }

  // --- Prepare VirtualBiomeField metadata & scalar maps

  p_bf->biome_labels = std::move(biome_labels);

  // remove stale scalar keys no longer in the LUT
  for (auto it = p_bf->scalars.begin(); it != p_bf->scalars.end();)
  {
    if (scalar_key_set.find(it->first) == scalar_key_set.end())
      it = p_bf->scalars.erase(it);
    else
      ++it;
  }

  std::vector<std::string> scalar_keys(scalar_key_set.begin(), scalar_key_set.end());
  for (const auto &key : scalar_keys)
    p_bf->ensure_scalar(key);

  // --- Optional global input normalization bounds

  float x_min = 0.0f;
  float x_max = 1.0f;
  float y_min = 0.0f;
  float y_max = 1.0f;

  if (normalize_inputs)
  {
    x_min = p_x->min(node.cfg().cm_cpu);
    x_max = p_x->max(node.cfg().cm_cpu);
    y_min = p_y->min(node.cfg().cm_cpu);
    y_max = p_y->max(node.cfg().cm_cpu);
  }

  // --- Assemble output channel pointers for tiled execution

  std::vector<hmap::VirtualArray *> out_ptrs      = p_bf->color_channels_ptr();
  const size_t                      scalar_offset = out_ptrs.size();

  for (const auto &key : scalar_keys)
    out_ptrs.push_back(&p_bf->scalars.at(key));

  const size_t id_offset = out_ptrs.size();
  out_ptrs.push_back(p_id);

  const size_t preview_offset = out_ptrs.size();
  for (auto *ch : p_preview->channels_ptr())
    out_ptrs.push_back(ch);

  // --- Compute tiles

  hmap::for_each_tile(
      {p_x, p_y},
      out_ptrs,
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile              &region,
          hmap::ICommunicator             &comm)
      {
        auto [pa_x, pa_y] = unpack<2>(p_arrays_in);
        if (!pa_x || !pa_y)
          return;

        hmap::Array ax = *pa_x;
        hmap::Array ay = *pa_y;

        if (normalize_inputs)
        {
          if (x_max > x_min)
            ax = (ax - x_min) / (x_max - x_min);
          if (y_max > y_min)
            ay = (ay - y_min) / (y_max - y_min);
        }

        hmap::BiomeField tile_bf;

        if (mode == BEM_DELAUNAY)
        {
          tile_bf = lut.bake_delaunay(ax,
                                      ay,
                                      control_points_count,
                                      seed,
                                      seed_ratio,
                                      max_iterations,
                                      seed_random_proba,
                                      propagate_random_proba,
                                      temperature,
                                      region,
                                      &comm);
        }
        else
        {
          tile_bf = lut.bake(ax, ay, temperature);
        }

        // write 7 surface role textures (3 channels each)
        auto copy_role = [&](const hmap::Texture &tex, size_t base_idx)
        {
          for (size_t c = 0; c < 3 && c < tex.channels.size(); ++c)
            if (p_arrays_out[base_idx + c])
              *p_arrays_out[base_idx + c] = tex.channels[c];
        };

        copy_role(tile_bf.colors.base, 0);
        copy_role(tile_bf.colors.dry, 3);
        copy_role(tile_bf.colors.subsoil, 6);
        copy_role(tile_bf.colors.sediment, 9);
        copy_role(tile_bf.colors.cliff, 12);
        copy_role(tile_bf.colors.ridge, 15);
        copy_role(tile_bf.colors.cover, 18);

        // write blended scalar maps
        for (size_t s = 0; s < scalar_keys.size(); ++s)
        {
          auto it = tile_bf.scalars.find(scalar_keys[s]);
          if (it != tile_bf.scalars.end() && p_arrays_out[scalar_offset + s])
            *p_arrays_out[scalar_offset + s] = it->second;
        }

        // write nearest biome IDs
        if (p_arrays_out[id_offset])
          *p_arrays_out[id_offset] = lut.eval(ax, ay);

        // write RGBA preview texture
        if (preview_mode == BPM_ID_COLORS)
        {
          auto it_r = tile_bf.scalars.find(PREVIEW_SCALAR_R);
          auto it_g = tile_bf.scalars.find(PREVIEW_SCALAR_G);
          auto it_b = tile_bf.scalars.find(PREVIEW_SCALAR_B);

          if (it_r != tile_bf.scalars.end() && p_arrays_out[preview_offset + 0])
            *p_arrays_out[preview_offset + 0] = it_r->second;
          if (it_g != tile_bf.scalars.end() && p_arrays_out[preview_offset + 1])
            *p_arrays_out[preview_offset + 1] = it_g->second;
          if (it_b != tile_bf.scalars.end() && p_arrays_out[preview_offset + 2])
            *p_arrays_out[preview_offset + 2] = it_b->second;
        }
        else
        {
          copy_role(tile_bf.colors.base, preview_offset);
        }

        if (preview_offset + 3 < p_arrays_out.size() && p_arrays_out[preview_offset + 3])
          *p_arrays_out[preview_offset + 3] = 1.0f;
      },
      node.cfg().cm_cpu);

  p_bf->sync_overlap_buffers();
  p_id->sync_overlap_buffers();
  p_preview->sync_overlap_buffers();
}

} // namespace hesiod

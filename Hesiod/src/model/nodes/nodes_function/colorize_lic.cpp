/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/colorize.hpp"
#include "highmap/virtual_array/virtual_texture.hpp"

#include "hesiod/app/enum_mappings.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_U       = "u";
constexpr const char *P_V       = "v";
constexpr const char *P_NOISE   = "noise";
constexpr const char *P_TEXTURE = "texture";

constexpr const char *A_KERNEL_LENGTH = "kernel_length";
constexpr const char *A_STEP_SIZE     = "step_size";
constexpr const char *A_CONTRAST      = "contrast";
constexpr const char *A_CMAP          = "cmap";
constexpr const char *A_REVERSE       = "reverse";
constexpr const char *A_SEED          = "seed";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_colorize_lic_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_U);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_V);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_NOISE);
  node.add_port<hmap::VirtualTexture>(gnode::PortType::OUT, P_TEXTURE, CONFIG_TEX(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("LIC");
  add_float(node, A_KERNEL_LENGTH, "Kernel Length", 16.f, 1.f, 128.f);
  add_float(node, A_STEP_SIZE, "Step Size", 0.5f, 0.1f, 4.f);
  add_float(node, A_CONTRAST, "Contrast", 0.65f, 0.f, 1.f);
  add_seed(node, A_SEED);

  node.set_current_category("Colormap");
  add_enum(node, A_CMAP, "Colormap", enum_mappings.cmap_map, "jet");
  add_bool(node, A_REVERSE, "Reverse Colormap", false);
  // clang-format on
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_colorize_lic_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_u     = node.get_value_ref<hmap::VirtualArray>(P_U);
  const auto *p_v     = node.get_value_ref<hmap::VirtualArray>(P_V);
  const auto *p_noise = node.get_value_ref<hmap::VirtualArray>(P_NOISE);
  auto       *p_tex   = node.get_value_ref<hmap::VirtualTexture>(P_TEXTURE);

  if (!p_u || !p_v || !p_tex)
    return;

  // --- Parameters

  const float    kernel_length = node.val<float>(A_KERNEL_LENGTH);
  const float    step_size     = node.val<float>(A_STEP_SIZE);
  const float    contrast      = node.val<float>(A_CONTRAST);
  const int      cmap          = node.val<int>(A_CMAP);
  const bool     reverse       = node.val<bool>(A_REVERSE);
  const uint32_t seed          = (uint32_t)node.val<int>(A_SEED);

  // --- Compute

  hmap::for_each_tile(
      {p_u, p_v, p_noise},
      p_tex->channels_ptr(),
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile & /* region */)
      {
        auto [pa_u, pa_v, pa_noise] = unpack<3>(p_arrays_in);

        hmap::Texture tex = hmap::colorize_lic(*pa_u,
                                               *pa_v,
                                               kernel_length,
                                               step_size,
                                               contrast,
                                               cmap,
                                               reverse,
                                               seed,
                                               pa_noise,
                                               nullptr);

        for (size_t ch = 0; ch < p_arrays_out.size(); ++ch)
        {
          if (ch < tex.channels.size())
            *p_arrays_out[ch] = std::move(tex.channels[ch]);
          else
            *p_arrays_out[ch] = 1.f;
        }
      },
      node.cfg().cm_cpu);

  p_tex->sync_overlap_buffers();
}

} // namespace hesiod

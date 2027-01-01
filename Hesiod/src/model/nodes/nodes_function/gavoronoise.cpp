/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/math/constants.hpp"
#include "highmap/opencl/gpu_opencl.hpp"
#include "highmap/primitives.hpp"

#include "hesiod/model/nodes/attributes.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------
constexpr const char *P_ANGLE    = "angle";
constexpr const char *P_CONTROL  = "control";
constexpr const char *P_DX       = "dx";
constexpr const char *P_DY       = "dy";
constexpr const char *P_ENVELOPE = "envelope";
constexpr const char *P_OUT      = "output";

constexpr const char *A_AMPLITUDE          = "amplitude";
constexpr const char *A_ANGLE              = "angle";
constexpr const char *A_ANGLE_SPREAD_RATIO = "angle_spread_ratio";
constexpr const char *A_BRANCH_STRENGTH    = "branch_strength";
constexpr const char *A_KW                 = "kw";
constexpr const char *A_KW_MULTIPLIER      = "kw_multiplier";
constexpr const char *A_LACUNARITY         = "lacunarity";
constexpr const char *A_OCTAVES            = "octaves";
constexpr const char *A_PERSISTENCE        = "persistence";
constexpr const char *A_RIDGE_REVERSE      = "ridge_reverse";
constexpr const char *A_RIDGE_SHARPENING   = "ridge_sharpening";
constexpr const char *A_SEED               = "seed";
constexpr const char *A_SLOPE_STRENGTH     = "slope_strength";
constexpr const char *A_Z_CUT_MAX          = "z_cut_max";
constexpr const char *A_Z_CUT_MIN          = "z_cut_min";

void setup_gavoronoise_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // port(s)
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DX);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_DY);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_CONTROL);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ENVELOPE);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ANGLE);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));

  // attribute(s)
  add_wavenumber(node, A_KW, "Spatial Frequency");
  add_seed(node, A_SEED, "Seed");
  add_float(node, A_AMPLITUDE, "amplitude", 0.05f, 0.001f, 0.2f);

  add_wavenumber(node,
                 A_KW_MULTIPLIER,
                 "kw_multiplier",
                 glm::vec2(8.f, 8.f),
                 0.f,
                 32.f,
                 true);
  add_float(node, A_ANGLE, "angle", 0.f, -180.f, 180.f);
  add_float(node, A_ANGLE_SPREAD_RATIO, "angle_spread_ratio", 1.f, 0.f, 1.f);
  add_float(node, A_SLOPE_STRENGTH, "slope_strength", 0.5f, 0.f, 8.f);
  add_float(node, A_BRANCH_STRENGTH, "branch_strength", 2.f, 0.f, 8.f);
  add_float(node, A_Z_CUT_MIN, "z_cut_min", 0.2f, -1.f, 2.f);
  add_float(node, A_Z_CUT_MAX, "z_cut_max", 1.f, -1.f, 2.f);
  add_int(node, A_OCTAVES, "Octaves", 8, 0, 32);
  add_float(node, A_PERSISTENCE, "Persistence", 0.4f, 0.f, 1.f);
  add_float(node, A_LACUNARITY, "Lacunarity", 2.f, 0.01f, 4.f);
  add_float(node, A_RIDGE_SHARPENING, "Ridge Sharpening", 0.1f, 0.f, 1.f);
  add_bool(node, A_RIDGE_REVERSE, "Reverse Ridge Sharpening", false);

  setup_post_process_heightmap_attributes(node,
                                          {.add_mix = false, .remap_active_state = true});
}

void compute_gavoronoise_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  hmap::VirtualArray *p_dx    = node.get_value_ref<hmap::VirtualArray>(P_DX);
  hmap::VirtualArray *p_dy    = node.get_value_ref<hmap::VirtualArray>(P_DY);
  hmap::VirtualArray *p_ctrl  = node.get_value_ref<hmap::VirtualArray>(P_CONTROL);
  hmap::VirtualArray *p_env   = node.get_value_ref<hmap::VirtualArray>(P_ENVELOPE);
  hmap::VirtualArray *p_out   = node.get_value_ref<hmap::VirtualArray>(P_OUT);
  hmap::VirtualArray *p_angle = node.get_value_ref<hmap::VirtualArray>(P_ANGLE);

  hmap::for_each_tile(
      {p_ctrl, p_dx, p_dy, p_angle},
      {p_out},
      [&node](std::vector<const hmap::Array *> p_arrays_in,
              std::vector<hmap::Array *>       p_arrays_out,
              const hmap::UvTile              &region)
      {
        auto [pa_ctrl, pa_dx, pa_dy, pa_angle] = unpack<4>(p_arrays_in);
        auto [pa_out]                          = unpack<1>(p_arrays_out);

        hmap::Array angle_deg(region.shape, node.val<float>(A_ANGLE));

        if (pa_angle)
          angle_deg += (*pa_angle) * hmap::cte::rad_to_deg;

        *pa_out = hmap::gpu::gavoronoise(region.shape,
                                         node.val_wavenumber(A_KW),
                                         node.val<int>(A_SEED),
                                         angle_deg,
                                         node.val<float>(A_AMPLITUDE),
                                         node.val<float>(A_ANGLE_SPREAD_RATIO),
                                         node.val_wavenumber(A_KW_MULTIPLIER),
                                         node.val<float>(A_SLOPE_STRENGTH),
                                         node.val<float>(A_BRANCH_STRENGTH),
                                         node.val<float>(A_Z_CUT_MIN),
                                         node.val<float>(A_Z_CUT_MAX),
                                         node.val<int>(A_OCTAVES),
                                         node.val<float>(A_PERSISTENCE),
                                         node.val<float>(A_LACUNARITY),
                                         node.val<float>(A_RIDGE_SHARPENING),
                                         node.val<bool>(A_RIDGE_REVERSE),
                                         pa_ctrl,
                                         pa_dx,
                                         pa_dy,
                                         region.uv_rect);
      },
      node.cfg().cm_gpu);

  // post-process
  post_apply_enveloppe(node, *p_out, p_env);
  post_process_heightmap(node, *p_out);
}

} // namespace hesiod

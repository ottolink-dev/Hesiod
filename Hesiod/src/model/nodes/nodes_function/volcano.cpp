/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/primitives.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_NOISE_Z      = "noise_z";
constexpr const char *P_ENVELOPE     = "envelope";
constexpr const char *P_OUT          = "output";
constexpr const char *P_VOLCANO_MASK = "volcano_mask";

constexpr const char *A_RADIUS             = "radius";
constexpr const char *A_RIM_EXP            = "rim_exp";
constexpr const char *A_SLOPE_EXP          = "slope_exp";
constexpr const char *A_CRATER_DEPTH       = "crater_depth";
constexpr const char *A_CRATER_WIDTH_RATIO = "crater_width_ratio";
constexpr const char *A_K_SMOOTHING        = "k_smoothing";
constexpr const char *A_SEED               = "seed";
constexpr const char *A_THETA_KW           = "theta_kw";
constexpr const char *A_NOISE_R_AMP        = "noise_r_amp";
constexpr const char *A_NOISE_R_EXP        = "noise_r_exp";
constexpr const char *A_OCTAVES            = "octaves";
constexpr const char *A_BREACH_ANGLE       = "breach_angle";
constexpr const char *A_BREACH_WIDTH_RATIO = "breach_width_ratio";
constexpr const char *A_BREACH_DEPTH       = "breach_depth";
constexpr const char *A_DOME_HEIGHT        = "dome_height";
constexpr const char *A_DOME_WIDTH         = "dome_width";
constexpr const char *A_CENTER             = "center";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_volcano_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_NOISE_Z);
  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_ENVELOPE);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUT, CONFIG(node));
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_VOLCANO_MASK, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Main");
  add_float(node, A_RADIUS, "Radius", 0.4f, 0.01f, 2.f);
  add_xy(node, A_CENTER, "Center");
  add_float(node, A_RIM_EXP, "Rim Exponent", 0.9f, 0.2f, 4.f);
  add_float(node, A_SLOPE_EXP, "Slope Exponent", 1.5f, 0.2f, 4.f);
  add_float(node, A_K_SMOOTHING, "Smooth Minimum", 0.05f, 0.f, 0.5f);

  node.set_current_category("Crater");
  add_float(node, A_CRATER_DEPTH, "Crater Depth", 0.35f, 0.f, 1.f);
  add_float(node, A_CRATER_WIDTH_RATIO, "Crater Width Ratio", 0.2f, 0.01f, 2.f);

  node.set_current_category("Breach");
  add_angle(node, A_BREACH_ANGLE, "Breach Angle", 0.f, -180.f, 180.f);
  add_float(node, A_BREACH_WIDTH_RATIO, "Breach Width Ratio", 0.875f, 0.01f, 4.f);
  add_float(node, A_BREACH_DEPTH, "Breach Depth", 0.f, 0.f, 1.f);

  node.set_current_category("Dome");
  add_float(node, A_DOME_HEIGHT, "Dome Height", 0.f, 0.f, 1.f);
  add_float(node, A_DOME_WIDTH, "Dome Width", 0.03f, 0.001f, 0.5f);

  node.set_current_category("Azimuthal Noise");
  add_seed(node, A_SEED, "Seed");
  add_float(node, A_THETA_KW, "Azimuthal Frequency", 2.f, 0.5f, 16.f);
  add_float(node, A_NOISE_R_AMP, "Radial Noise Amp", 0.15f, 0.f, 1.f);
  add_float(node, A_NOISE_R_EXP, "Radial Noise Exp", 2.f, 0.1f, 4.f);
  add_int(node, A_OCTAVES, "Octaves", 8, 0, 16);
  // clang-format on

  setup_post_process_heightmap_attributes(
      node,
      {.add_mix = false, .remap_active_state = false});
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_volcano_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_noise_z = node.get_value_ref<hmap::VirtualArray>(P_NOISE_Z);
  const auto *p_env     = node.get_value_ref<hmap::VirtualArray>(P_ENVELOPE);
  auto       *p_out     = node.get_value_ref<hmap::VirtualArray>(P_OUT);
  auto       *p_mask    = node.get_value_ref<hmap::VirtualArray>(P_VOLCANO_MASK);

  if (!p_out)
    return;

  // --- Parameters

  // clang-format off
  const auto radius             = node.val<float>(A_RADIUS);
  const auto rim_exp            = node.val<float>(A_RIM_EXP);
  const auto slope_exp          = node.val<float>(A_SLOPE_EXP);
  const auto crater_depth       = node.val<float>(A_CRATER_DEPTH);
  const auto crater_width_ratio = node.val<float>(A_CRATER_WIDTH_RATIO);
  const auto k_smoothing        = node.val<float>(A_K_SMOOTHING);
  const auto seed               = node.val<int>(A_SEED);
  const auto theta_kw           = node.val<float>(A_THETA_KW);
  const auto noise_r_amp        = node.val<float>(A_NOISE_R_AMP);
  const auto noise_r_exp        = node.val<float>(A_NOISE_R_EXP);
  const auto octaves            = node.val<int>(A_OCTAVES);
  const auto breach_angle       = node.val<float>(A_BREACH_ANGLE);
  const auto breach_width_ratio = node.val<float>(A_BREACH_WIDTH_RATIO);
  const auto breach_depth       = node.val<float>(A_BREACH_DEPTH);
  const auto dome_height        = node.val<float>(A_DOME_HEIGHT);
  const auto dome_width         = node.val<float>(A_DOME_WIDTH);
  const auto center             = node.val<glm::vec2>(A_CENTER);
  // clang-format on

  const float crater_width = crater_width_ratio * radius;
  const float breach_width = breach_width_ratio * radius;

  // --- Compute

  hmap::for_each_tile(
      {p_noise_z},
      {p_out, p_mask},
      [&](std::vector<const hmap::Array *> p_arrays_in,
          std::vector<hmap::Array *>       p_arrays_out,
          const hmap::UvTile              &region)
      {
        auto [pa_noise_z]     = unpack<1>(p_arrays_in);
        auto [pa_out, pa_msk] = unpack<2>(p_arrays_out);

        *pa_out = hmap::volcano(region.shape,
                                radius,
                                rim_exp,
                                slope_exp,
                                crater_depth,
                                crater_width,
                                k_smoothing,
                                static_cast<std::uint32_t>(seed),
                                theta_kw,
                                noise_r_amp,
                                noise_r_exp,
                                octaves,
                                breach_angle,
                                breach_width,
                                breach_depth,
                                dome_height,
                                dome_width,
                                {0.f, 0.f},
                                pa_noise_z,
                                center,
                                pa_msk,
                                region.uv_rect);
      },
      node.cfg().cm_cpu);

  // --- Post-process

  post_apply_enveloppe(node, *p_out, p_env);
  post_process_heightmap(node, *p_out);
}

} // namespace hesiod

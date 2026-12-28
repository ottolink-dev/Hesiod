/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/range.hpp"

#include "meta/metadata/keys.hpp"

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/post_process.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_INPUT  = "input";
constexpr const char *P_OUTPUT = "output";

constexpr const char *A_REMAP               = "remap";
constexpr const char *A_INVERSE             = "inverse";
constexpr const char *A_CLAMP_AND_NORMALIZE = "clamp_and_normalize";
constexpr const char *A_MULTIPLIER          = "multiplier";
constexpr const char *A_SMOOTH_TRANSITION   = "smooth_transition";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_remap_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_INPUT);
  node.add_port<hmap::VirtualArray>(gnode::PortType::OUT, P_OUTPUT, CONFIG(node));

  // --- Attributes

  // clang-format off
  node.set_current_category("Output Range");
  auto &remap_attr = add_range(node, A_REMAP, "Output Range", {0.f, 1.f}, -1.f, 2.f, true);
  remap_attr.metadata().try_add(std::string(meta::keys::ui::show_toggle), false);
  add_bool(node, A_INVERSE, "Invert Output", false);

  node.set_current_category("Clamp & Normalize");
  add_bool(node, A_CLAMP_AND_NORMALIZE, "Clamp and Normalize", false);
  add_float(node, A_MULTIPLIER, "Std. Dev. Multiplier", 2.5f, 0.1f, 6.f);
  add_bool(node, A_SMOOTH_TRANSITION, "Smooth Transition", true);
  // clang-format on

  set_enabled_by(node, A_CLAMP_AND_NORMALIZE, {A_MULTIPLIER, A_SMOOTH_TRANSITION});
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_remap_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs / Outputs

  const auto *p_in  = node.get_value_ref<hmap::VirtualArray>(P_INPUT);
  auto       *p_out = node.get_value_ref<hmap::VirtualArray>(P_OUTPUT);

  if (!p_in || !p_out)
    return;

  // --- Parameters

  const glm::vec2 range               = node.val<glm::vec2>(A_REMAP);
  const bool      inverse             = node.val<bool>(A_INVERSE);
  const bool      clamp_and_normalize = node.val<bool>(A_CLAMP_AND_NORMALIZE);
  const float     multiplier          = node.val<float>(A_MULTIPLIER);
  const bool      smooth_transition   = node.val<bool>(A_SMOOTH_TRANSITION);

  // --- Compute

  hmap::copy_data(*p_in, *p_out, node.cfg().cm_cpu);

  if (clamp_and_normalize)
    post_apply_normalize_and_clip(node,
                                  *p_out,
                                  multiplier,
                                  smooth_transition,
                                  /*range_01=*/true);

  if (inverse)
    p_out->inverse(node.cfg().cm_cpu);

  p_out->remap(range.x, range.y, node.cfg().cm_cpu);
}

} // namespace hesiod

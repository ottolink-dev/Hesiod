/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */

/**
 * @file gpu_fallback.hpp
 * @brief Runs the GPU version of an algorithm, or its CPU version if it fails.
 */
#pragma once
#include <exception>

#include "hesiod/logger.hpp"
#include "hesiod/model/graph/graph_config.hpp"
#include "hesiod/model/nodes/base_node.hpp"

namespace hesiod
{

/// The GPU version can fail on a large map (memory of the device): the result of the
/// slower CPU version is better than a graph which stops. Both functions have to start
/// from the inputs, the first one may have modified its outputs before failing.
template <typename GpuFn, typename CpuFn>
void compute_gpu_or_cpu(const BaseNode &node, GpuFn &&gpu_fn, CpuFn &&cpu_fn)
{
  try
  {
    gpu_fn();
  }
  catch (const std::exception &e)
  {
    Logger::log()->warn("node [{}]/[{}]: GPU computation failed ({}), using the CPU",
                        node.get_label(),
                        node.get_id(),
                        e.what());
    cpu_fn();
  }
}

/// Average width of the tiles, with their overlap. Some HighMap parameters are relative
/// to the width of the array: a node which used to work on tiles and now works on the
/// whole map converts them with this width, to keep the look of the existing projects.
inline float mean_tile_width(const GraphConfig &cfg)
{
  // the tiles on the left and right borders have a single overlap
  return float(cfg.tile_shape.x) +
         2.f * float(cfg.halo) * (1.f - 1.f / float(cfg.tiling.x));
}

} // namespace hesiod

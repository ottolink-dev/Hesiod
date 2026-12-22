/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "highmap/export.hpp"
#include "highmap/transform.hpp"

#include "hesiod/app/enum_mappings.hpp"
#include "hesiod/app/hesiod_application.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/attributes.hpp"
#include "hesiod/model/nodes/base_node.hpp"
#include "hesiod/model/nodes/node_factory.hpp"
#include "hesiod/model/utils.hpp"

namespace hesiod
{

// -----------------------------------------------------------------------------
// Ports & Attributes
// -----------------------------------------------------------------------------

constexpr const char *P_IN = "input";

constexpr const char *A_FILENAME    = "fname";
constexpr const char *A_PATTERN     = "pattern";
constexpr const char *A_FORMAT      = "format";
constexpr const char *A_AUTO_EXPORT = "auto_export";
constexpr const char *A_FORCE_SHAPE = "force_shape";
constexpr const char *A_FLIP_X      = "flip_x";
constexpr const char *A_FLIP_Y      = "flip_y";

// -----------------------------------------------------------------------------
// Setup
// -----------------------------------------------------------------------------

void setup_export_heightmap_node(BaseNode &node)
{
  Logger::log()->trace("setup node {}", node.get_label());

  // --- Ports

  node.add_port<hmap::VirtualArray>(gnode::PortType::IN, P_IN);

  // --- Attributes

  std::vector<std::string> choices = {"Unchanged", "2^N", "2^N + 1"};

  // clang-format off
  node.set_current_category("Filename");
  add_filename(node, A_FILENAME, "Filename", "hmap.png", "*", true);
  add_string(node, A_PATTERN, "Filename Pattern", "{FILENAME}.{EXT}");

  node.set_current_category("Export Parameters");
  add_enum(node, A_FORMAT, "File Format", enum_mappings.heightmap_export_format_map, "png (16 bit)");
  add_bool(node, A_AUTO_EXPORT, "Auto Export on Node Update", false);
  add_choice(node, A_FORCE_SHAPE, "Force Export Shape", choices, "Unchanged");
  add_bool(node, A_FLIP_X, "Flip-X", false);
  add_bool(node, A_FLIP_Y, "Flip-Y", false);
  // clang-format on
}

// -----------------------------------------------------------------------------
// Compute
// -----------------------------------------------------------------------------

void compute_export_heightmap_node(BaseNode &node)
{
  Logger::log()->trace("computing node [{}]/[{}]", node.get_label(), node.get_id());

  // --- Inputs

  auto *p_in = node.get_value_ref<hmap::VirtualArray>(P_IN);

  if (!p_in)
    return;

  // --- Params

  const auto auto_export = node.is_export_forced() || node.val<bool>(A_AUTO_EXPORT);
  auto       fname       = node.val<std::filesystem::path>(A_FILENAME);
  const auto pattern     = node.val<std::string>(A_PATTERN);
  const auto format      = node.val_enum<ExportFormat>(A_FORMAT);
  const auto force_shape = node.val<std::string>(A_FORCE_SHAPE);
  const auto flip_x      = node.val<bool>(A_FLIP_X);
  const auto flip_y      = node.val<bool>(A_FLIP_Y);

  if (!auto_export)
  {
    Logger::log()->trace(
        "compute_export_heightmap_node: [{}]/[{}]: auto export is disabled",
        node.get_node_type(),
        node.get_id());
    return;
  }

  // --- Prepare filename

  std::string default_ext;
  switch (format)
  {
  case ExportFormat::PNG8BIT:
  case ExportFormat::PNG16BIT:
    default_ext = ".png";
    break;
  case ExportFormat::EXR32BIT:
    default_ext = ".exr";
    break;
  case ExportFormat::RAW16BIT:
    default_ext = ".raw";
    break;
  }
  fname = ensure_extension(fname, default_ext);

  // --- Convert input

  hmap::Array array = p_in->to_array(node.cfg().cm_cpu);

  // --- Force array shape if requested

  if (force_shape != "Unchanged")
  {
    int        px        = (int)std::log2(node.cfg().shape.x);
    int        py        = (int)std::log2(node.cfg().shape.y);
    glm::ivec2 new_shape = {std::pow(2, px), std::pow(2, py)};

    if (force_shape == "2^N + 1")
    {
      new_shape.x++;
      new_shape.y++;
    }

    Logger::log()->trace("compute_export_heightmap_node: export shape = ({}, {})",
                         new_shape.x,
                         new_shape.y);

    array = array.resample_to_shape_bicubic(new_shape);
  }

  // --- Flip if requested

  if (flip_x)
    hmap::flip_lr(array);
  if (flip_y)
    hmap::flip_ud(array);

  // --- Export using make_unique_filename

  std::unordered_map<std::string, std::string> replacements = get_standard_replacements(
      node,
      fname);

  std::filesystem::path export_path = make_unique_filename(fname.parent_path(),
                                                           pattern,
                                                           replacements);

  Logger::log()->trace("compute_export_heightmap_node: [{}]/[{}]: export path = {}",
                       node.get_node_type(),
                       node.get_id(),
                       export_path.string());

  node.add_exported_file(export_path);

  switch (format)
  {
  case ExportFormat::PNG8BIT:
  {
    array.to_png_grayscale(export_path.string(), CV_8U);
    break;
  }
  case ExportFormat::PNG16BIT:
  {
    array.to_png_grayscale(export_path.string(), CV_16U);
    break;
  }
  case ExportFormat::EXR32BIT:
  {
    array.to_exr(export_path.string());
    break;
  }
  case ExportFormat::RAW16BIT:
  {
    array.to_raw_16bit(export_path.string());
    break;
  }
  }
}

} // namespace hesiod

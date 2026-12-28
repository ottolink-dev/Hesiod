/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include "meta_qt/container_group_widget.hpp"
#include <fstream>
#include <stdexcept>

#include "hesiod/logger.hpp"
#include "hesiod/model/nodes/biome_texture_node.hpp"
#include "hesiod/model/nodes/node_factory.hpp"
#include "hesiod/model/utils.hpp"

#include "hesiod/gui/widgets/utils/gui_utils.hpp"

// specific nodes
#include "hesiod/model/nodes/node_in_node.hpp"
#include "hesiod/model/nodes/node_out_node.hpp"
#include "hesiod/model/nodes/terrain_merge_node.hpp"

// setup node, create ports, attributes, define compute function,
// define attributes tooltips...
#define SETUP_NODE(NodeType, node_type)                                                  \
  case str2int(#NodeType):                                                               \
    setup_##node_type##_node(*sptr);                                                     \
    sptr->set_compute_fct(&compute_##node_type##_node);                                  \
    sptr->update_attributes_tool_tip();                                                  \
    sptr->finalize_attributes();                                                         \
    break;

namespace hesiod
{

// HELPERS
constexpr unsigned int str2int(const char *str, int h = 0)
{
  // https://stackoverflow.com/questions/16388510
  return !str[h] ? 5381 : (str2int(str, h + 1) * 33) ^ str[h];
}

void dump_node_inventory(const std::string &fname)
{
  Logger::log()->trace("dump_node_inventory");

  std::map<std::string, std::string> ni = hesiod::get_node_inventory();

  // --- export to mermaid also

  std::fstream f;
  f.open(fname + ".csv", std::ios::out);

  for (auto [name, category] : ni)
  {
    f << name << ";";
    for (auto v : split_string(category, '/'))
      f << v << ";";
    f << "\n";
  }

  f.close();

  // --- export to mermaid also

  f.open(fname + ".mmd", std::ios::out);

  f << "---\n";
  f << "title: Hesiod nodes\n";
  f << "---\n";
  f << "flowchart LR\n";

  std::vector<std::string> edges = {};

  for (auto [name, category] : ni)
  {
    std::vector<std::string> categories = split_string(category, '/');
    categories.insert(categories.begin(), "NODES[(NODES)]");
    categories.push_back("#" + name + "([" + name + "])");

    for (size_t k = 0; k < categories.size() - 1; k++)
    {
      std::string new_edge = categories[k] + " --> " + categories[k + 1];

      if (std::find(edges.begin(), edges.end(), new_edge) == edges.end())
      {
        edges.push_back(new_edge);
        f << new_edge << "\n";
      }
    }

    f << "style " << "#" + name << " fill:#f9f\n";
  }

  f.close();
}

void dump_node_documentation_stub(const std::string         &fname,
                                  std::weak_ptr<GraphConfig> config)
{
  Logger::log()->trace("dump_node_documentation_stub");

  std::map<std::string, std::string> ni = hesiod::get_node_inventory();

  nlohmann::json json;
  for (auto [name, category] : ni)
  {
    std::shared_ptr<gnode::Node> p_node = node_factory(name, config);
    hesiod::BaseNode *p_base_node = dynamic_cast<hesiod::BaseNode *>(p_node.get());
    json[name] = p_base_node->node_parameters_to_json();
  }

  std::fstream f;
  f.open(fname, std::ios::out);
  f << json.dump(4) << "\n";
  f.close();
}

void dump_node_settings_screenshots()
{
  Logger::log()->trace("dump_node_settings_screenshots");

  // use default, not important
  auto config = std::make_shared<hesiod::GraphConfig>();

  std::map<std::string, std::string> ni = hesiod::get_node_inventory();

  nlohmann::json json;
  for (auto [name, category] : ni)
  {
    std::shared_ptr<gnode::Node> p_node = node_factory(name, config);
    hesiod::BaseNode *p_base_node = dynamic_cast<hesiod::BaseNode *>(p_node.get());

    QWidget *widget = new meta::qt::ContainerGroupWidget(
        p_base_node->get_meta_group(),
        meta::qt::ContainerRenderOptions{},
        nullptr);

    render_widget_screenshot(widget, p_base_node->get_label() + "_settings.png", QSize());
  }
}

std::map<std::string, std::string> get_node_inventory()
{
  std::map<std::string, std::string> node_inventory = {
      {"Abs", "Math/Base"},
      {"AbsSmooth", "Math/Base"},
      {"AeolianErosion", "WIP"}, // "Erosion"
      {"AreaRemove", "Terrain Features/Morphology"},
      {"Badlands", "Primitive/Geological"},
      {"Band", "Primitive/Function"},
      {"BasaltField", "Primitive/Geological"},
      {"BasinUplift", "Erosion/Stratify"},
      {"BiomeMap", "Biomes"},
      {"BiomeMask", "Biomes"},
      {"BiomeScalar", "Biomes"},
      {"BiomeTexture", "Biomes"},
      {"Blend", "Operator/Blend"},
      {"Blend3", "Operator/Blend"},
      {"BlenderBridge", "Bridges"},
      {"BlendPoissonBf", "Operator/Blend"},
      {"Brush", "Primitive/Authoring"},
      {"NodeIn", "Graph IO"},
      {"NodeOut", "Graph IO"},
      {"TerrainMerge", "Graph IO"},
      {"Bump", "Primitive/Function"},
      {"Caldera", "WIP"}, // "Primitive/Geological"},
      {"Clamp", "Filter/Range"},
      {"ClampOblique", "Filter/Range"},
      {"Circus", "Primitive/Geological"},
      {"ClimateSimulation", "Biomes"},
      {"Cloud", "Geometry/Cloud"},
      {"CloudFromCsv", "Geometry/Cloud"},
      {"CloudMerge", "Geometry/Cloud"},
      {"CloudLattice", "Geometry/Cloud"},
      {"CloudRandom", "Geometry/Cloud"},
      {"CloudRandomDensity", "Geometry/Cloud"},
      {"CloudRandomDistance", "Geometry/Cloud"},
      {"CloudRandomPowerLaw", "Geometry/Cloud"},
      {"CloudRandomWeibull", "Geometry/Cloud"},
      {"CloudRemapValues", "Geometry/Cloud"},
      {"CloudScale", "Geometry/Cloud"},
      {"CloudSDF", "Geometry/Cloud"},
      {"CloudSetValues", "Geometry/Cloud"},
      {"CloudShuffle", "Geometry/Cloud"},
      {"CloudToArrayInterp", "Geometry/Cloud"},
      {"CloudToForest", "Flora"},
      {"CloudToPath", "Geometry/Cloud"},
      {"CloudToRocks", "Rock"},
      {"CloudToVectors", "Geometry/Cloud"},
      {"CoastalErosionDiffusion", "Erosion/Water"},
      {"CoastalErosionProfile", "Erosion/Water"},
      {"CoastalFetch", "WIP"}, // "Terrain Features/Advanced"},
      {"CellularNoise", "Primitive/Coherent"},
      {"CoherentNoise", "Primitive/Coherent"},
      {"ColorAdjust", "Texture"},
      {"ColorizeBivariate", "Texture"},
      {"ColorizeGradient", "Texture"},
      {"ColorizeLIC", "Texture"},
      {"ColorizeSolid", "Texture"},
      {"CombineMask", "Terrain Features/Mask Operations"},
      {"Compare", "Debug"},
      {"Cone", "Primitive/Function"},
      {"Constant", "Primitive/Function"},
      {"ConvolveSVD", "Math/Convolution"},
      {"Cos", "Math/Base"},
      {"Crater", "Primitive/Geological"},
      {"CraterField", "Primitive/Geological"},
      {"Curvatures", "Terrain Features"},
      {"Debug", "Debug"},
      {"Dendry", "WIP"},
      {"DepositionFillHoles", "Erosion/Deposition"},
      {"DepressionFilling", "Erosion/Deposition"},
      {"DirectionalBlur", "Filter/Smoothing"},
      {"DistanceShaper", "Terrain Features/Morphology"},
      {"DistanceTransform", "Terrain Features/Morphology"},
      {"ExpandShrink", "Filter/Recast"},
      {"ExportAsset", "Export"},
      {"ExportAsCubemap", "WIP"}, // "Export"},
      {"ExportCloud", "Export"},
      {"ExportCloudToPly", "Export"},
      {"ExportForest", "Export"},
      {"ExportHeightmap", "Export"},
      {"ExportHeightmapStreamed", "Export"},
      {"ExportNormalMap", "Export"},
      {"ExportPath", "Export"},
      {"ExportPointsToPly", "Export"},
      {"ExportRocks", "Export"},
      {"ExportScene", "WIP"},
      {"ExportTexture", "Export"},
      {"ExportTextureStreamed", "Export"},
      {"ExportTiled", "Export"},
      {"Falloff", "Boundaries"},
      {"FillMaskedHoles", "Operator/Resynthesis"},
      {"FillTalus", "Filter/Advanced Filters"},
      {"FindCutPath", "Geometry/Path"},
      {"FlatbedCarve", "Hydrology"},
      {"FlattenAroundPoints", "Geometry/Cloud"},
      {"Flip", "Operator/Transform"},
      {"FloodingFromBoundaries", "Hydrology"},
      {"FloodingFromPoint", "Hydrology"},
      {"FloodingLakeSystem", "Hydrology"},
      {"FloodingUniformLevel", "Hydrology"},
      {"FlowFixingMST", "WIP"},           // "Hydrology"},
      {"FlowFixingPriorityFlood", "WIP"}, // "Hydrology"},
      {"FlowSimulation", "Hydrology"},
      {"FlowSimulationViscous", "Hydrology"},
      {"FlowStream", "WIP"}, // Hydrology
      {"Fold", "Filter/Recast"},
      {"ForestProcess", "Flora"},
      {"GaborWaveFbm", "Primitive/Coherent"},
      {"Gain", "Filter/Recurve"},
      {"GammaCorrection", "Filter/Recurve"},
      {"GammaCorrectionLocal", "Filter/Recurve"},
      {"GaussianDecay", "Math/Base"},
      {"GaussianPulse", "Primitive/Function"},
      {"Gavoronoise", "Primitive/Coherent"},
      {"Gradient", "Math/Gradient"},
      {"GradientAngle", "Math/Gradient"},
      {"GradientNorm", "Math/Gradient"},
      {"GradientTalus", "Math/Gradient"},
      {"HeightmapToKernel", "Converter"},
      {"HeightmapToMask", "Converter"},
      {"HeightmapToNormalMap", "Converter"},
      {"HeightmapToRGBA", "Converter"},
      {"HemisphereFieldFbm", "Primitive/Coherent"},
      {"HydraulicBlur", "WIP"},     // "Erosion/Hydraulic"
      {"HydraulicMcDonald", "WIP"}, // "Erosion/Hydraulic"},
      {"HydraulicMise", "Erosion/Hydraulic"},
      {"HydraulicParticle", "Erosion/Hydraulic"},
      {"HydraulicProcedural", "WIP"}, // "Erosion/Hydraulic"},
      {"HydraulicSchott", "WIP"},     // "Erosion/Hydraulic"
      {"HydraulicStreamLog", "Erosion/Hydraulic"},
      {"HydraulicVpipes", "WIP"}, // "Erosion/Hydraulic"
      {"ImportHeightmap", "Export"},
      {"ImportTexture", "Export"},
      {"Inverse", "Math/Base"},
      {"Island", "Primitive/Geological"},
      {"IslandChain", "Primitive/Geological"},
      {"IslandLandMask", "Primitive/Geological"},
      {"Jagged", "Filter/Recast"},
      {"KernelCupola", "Primitive/Kernel"},
      {"KernelDiskSmooth", "Primitive/Kernel"},
      {"KernelGabor", "Primitive/Kernel"},
      {"KernelPrim", "Primitive/Kernel"},
      {"KmeansClustering2", "Terrain Features/Clustering"},
      {"KmeansClustering3", "Terrain Features/Clustering"},
      {"Kuwahara", "WIP"}, // Filter/Smoothing
      {"Laplace", "Filter/Smoothing"},
      {"Lerp", "Math/Base"},
      {"LocalMetrics", "Terrain Features"},
      {"LooseSymmetry", "Operator/Transform"},
      {"LevelSetCurvature", "WIP"}, // "Terrain Features/Advanced"},
      {"MakeBinary", "Terrain Features/Morphology"},
      {"MakePeriodic", "Operator/Tiling"},
      {"MakePeriodicStitching", "Operator/Tiling"},
      {"MeanShift", "WIP"},
      {"Median3x3", "Filter/Smoothing"},
      {"MergeWaterDepths", "Hydrology"},
      {"MixNormalMap", "Texture"},
      {"MixTexture", "Texture"},
      {"MixTextureMasked", "Texture"},
      {"Mixer", "Operator/Blend"},
      {"MorphologicalOperators", "Terrain Features"},
      {"MountainCone", "Primitive/Geological"},
      {"MountainInselberg", "Primitive/Geological"},
      {"MountainRangeRadial", "WIP"}, // , "Primitive/Geological"},
      {"MountainStump", "Primitive/Geological"},
      {"MountainTibesti", "Primitive/Geological"},
      {"Mudslide", "WIP"}, // "Erosion"},
      {"Multisteps", "Primitive/Geological"},
      {"NormalMapToHeightmap", "WIP"},
      {"Paraboloid", "Primitive/Function"},
      {"Path", "Geometry/Path"},
      {"PathDig", "Geometry/Path"},
      {"PathFind", "Geometry/Path"},
      {"PathFromCsv", "Geometry/Path"},
      {"PathNoise", "Geometry/Path"},
      {"PathResample", "Geometry/Path"},
      {"PathSDF", "Geometry/Path"},
      {"PathSetValues", "Geometry/Path"},
      {"PathToCloud", "Geometry/Path"},
      {"PathToHeightmap", "Geometry/Path"},
      {"PathTransform", "Geometry/Path"},
      {"PlaceRocksProcedural", "Rock"},
      {"Phasor", "Primitive/Coherent"},
      {"Plateau", "Filter/Recurve"},
      {"Plates", "Primitive/Geological"},
      {"PolarShape", "Primitive/Function"},
      {"PolygonField", "Primitive/Coherent"},
      {"PolygonFieldFbm", "Primitive/Coherent"},
      {"PostProcess", "Filter"},
      {"Preview", "Debug"},
      {"ProjectTalus", "Filter"},
      {"QuadSurface", "Primitive/Function"},
      {"QuiltingBlend", "Operator/Resynthesis"},
      {"QuiltingExpand", "Operator/Resynthesis"},
      {"QuiltingShuffle", "Operator/Resynthesis"},
      {"RadialDisplacementToXy", "Math"},
      {"RecastCliff", "Filter/Recast"},
      {"Recurve", "Filter/Recurve"},
      {"RecurveKura", "Filter/Recurve"},
      {"RelativeDistanceFromSkeleton", "Terrain Features/Morphology"},
      {"Remap", "Filter/Range"},
      {"Rescale", "Filter/Range"},
      {"ReverseAboveThreshold", "Filter/Recurve"},
      {"RidgeAccentuate", "Filter/Advanced Filters"},
      {"Ridgelines", "Primitive/Authoring"},
      {"Rift", "Primitive/Geological"},
      {"Rifts", "Erosion/Hydraulic"},
      {"RockSimulation", "Rock"},
      {"RocksProcess", "Rock"},
      {"RocksToHeightmap", "Rock"},
      {"Rotate", "Operator/Transform"},
      {"RotateDisplacement", "Math"},
      {"Rugosity", "Terrain Features/Advanced"},
      {"Saturate", "Filter/Recurve"},
      {"ScanMask", "Terrain Features/Mask Operations"},
      {"SedimentDeposition", "WIP"}, // "Erosion/Deposition"
      {"SeedForest", "Flora"},
      {"SelectCurvature", "Terrain Features/Selector"},
      {"SelectMultiband3", "Terrain Features/Selector"},
      {"SelectSlope", "Terrain Features/Selector"},
      {"SelectSoil", "Terrain Features/Selector"},
      {"SelectTransitions", "Terrain Features/Selector"},
      {"SelectValue", "Terrain Features/Selector"},
      {"SetAlpha", "Texture"},
      {"SetBorders", "Boundaries"},
      {"ShatteredPeak", "Primitive/Geological"},
      {"ShiftElevation", "Filter/Range"},
      {"Skeleton", "Terrain Features/Morphology"},
      {"Slope", "Primitive/Function"},
      {"SmoothCpulse", "Filter/Smoothing"},
      {"SmoothFill", "Filter/Smoothing"},
      {"SmoothFillHoles", "Filter/Smoothing"},
      {"SmoothFillSmearPeaks", "Filter/Smoothing"},
      {"Smoothstep", "Math/Base"},
      {"SnowMeltingMap", "Hydrology"},
      {"SnowSimulation", "WIP"}, // , "Hydrology"},
      {"Snowpack", "Hydrology"},
      {"SpectralEqualizer", "Filter"},
      {"Stamping", "Primitive/Authoring"},
      {"Step", "Primitive/Function"},
      {"Strata", "Erosion/Stratify"},
      {"StrataCells", "Erosion/Stratify"},
      {"StrataPlates", "Erosion/Stratify"},
      {"StrataTerrace", "Erosion/Stratify"},
      {"TerrainTexture", "Texture"},
      {"TextureAdvectionParticle", "Texture"},
      {"TextureQuiltingExpand", "Texture"},
      {"TextureQuiltingShuffle", "Texture"},
      {"TextureSelectColor", "Texture"},
      {"TextureSplitChannels", "Texture"},
      {"TextureToHeightmap", "Texture"},
      {"TextureUvChecker", "Texture"},
      {"TextureTransform", "Texture"},
      {"Thermal", "Erosion/Deposition"},
      {"ThermalFlatten", "Erosion/Deposition"},
      {"ThermalScree", "Erosion/Deposition"},
      {"Thru", "Routing"},
      {"Toggle", "Routing"},
      {"Transfer", "Operator/Blend"},
      {"Translate", "Operator/Transform"},
      {"ValleyFill", "Erosion/Deposition"},
      {"ValleyHead", "Primitive/Geological"},
      {"ValleyWidth", "Terrain Features/Landform"},
      {"Volcano", "Primitive/Geological"},
      {"Warp", "Operator/Transform"},
      {"WaterDepthDryOut", "Hydrology"},
      {"WaterDepthFromMask", "Hydrology"},
      {"WaterElevationFromDepth", "Hydrology"},
      {"WaterMask", "Hydrology"},
      {"WatershedRidge", "Erosion/Water"},
      {"WaveDune", "Primitive/Function"},
      {"WaveletNoise", "Primitive/Coherent"},
      {"WaveSine", "Primitive/Function"},
      {"WaveSquare", "Primitive/Function"},
      {"WaveTriangular", "Primitive/Function"},
      {"White", "Primitive/Random"},
      {"WhiteDensityMap", "Primitive/Random"},
      {"WhiteSparse", "Primitive/Random"},
      {"WindSimulation", "Biomes"},
      {"Zoom", "Operator/Transform"},
  };

  return node_inventory;
} // namespace hesiod

std::shared_ptr<gnode::Node> node_factory(const std::string         &node_type,
                                          std::weak_ptr<GraphConfig> config)
{
  // --- specialized nodes

  if (node_type == "TerrainMerge")
  {
    auto sptr = std::make_shared<hesiod::TerrainMergeNode>(node_type, config);
    setup_terrain_merge_node(*sptr);
    sptr->set_compute_fct(&compute_terrain_merge_node);
    return sptr;
  }

  if (node_type == "NodeIn")
  {
    auto sptr = std::make_shared<hesiod::NodeInNode>(node_type, config);
    setup_node_in_node(*sptr);
    sptr->set_compute_fct(&compute_node_in_node);
    sptr->finalize_attributes();
    return sptr;
  }
  else if (node_type == "NodeOut")
  {
    auto sptr = std::make_shared<hesiod::NodeOutNode>(node_type, config);
    setup_node_out_node(*sptr);
    sptr->set_compute_fct(&compute_node_out_node);
    sptr->finalize_attributes();
    return sptr;
  }
  else if (node_type == "BiomeTexture")
  {
    auto sptr = std::make_shared<hesiod::BiomeTextureNode>(node_type, config);
    setup_biome_texture_node(*sptr);
    sptr->set_compute_fct(&compute_biome_texture_node);
    sptr->finalize_attributes();
    return sptr;
  }

  // --- generic nodes

  auto sptr = std::make_shared<hesiod::BaseNode>(node_type, config);

  switch (str2int(node_type.c_str()))
  {
    SETUP_NODE(BlenderBridge, blender_bridge);
    SETUP_NODE(Debug, debug);
    SETUP_NODE(ExportHeightmap, export_heightmap);
    SETUP_NODE(FloodingUniformLevel, flooding_uniform_level);
    SETUP_NODE(GaborWaveFbm, gabor_wave_fbm);
    SETUP_NODE(Gain, gain);
    SETUP_NODE(HydraulicStreamLog, hydraulic_stream_log);
    SETUP_NODE(CoherentNoise, coherent_noise);
    SETUP_NODE(Preview, preview);
    SETUP_NODE(SmoothCpulse, smooth_cpulse);
    SETUP_NODE(Toggle, toggle);
    SETUP_NODE(Thru, thru);

#ifndef HESIOD_MINIMAL_NODE_SET
    SETUP_NODE(Abs, abs);
    SETUP_NODE(AbsSmooth, abs_smooth);
    SETUP_NODE(AeolianErosion, aeolian_erosion);
    SETUP_NODE(AreaRemove, area_remove);
    SETUP_NODE(Badlands, badlands);
    SETUP_NODE(Band, band);
    SETUP_NODE(BasaltField, basalt_field);
    SETUP_NODE(BasinUplift, basin_uplift);
    SETUP_NODE(BiomeMap, biome_map);
    SETUP_NODE(BiomeMask, biome_mask);
    SETUP_NODE(BiomeScalar, biome_scalar);
    SETUP_NODE(Blend, blend);
    SETUP_NODE(Blend3, blend3);
    SETUP_NODE(BlendPoissonBf, blend_poisson_bf);
    SETUP_NODE(Brush, brush);
    SETUP_NODE(Bump, bump);
    SETUP_NODE(Caldera, caldera);
    SETUP_NODE(Clamp, clamp);
    SETUP_NODE(ClampOblique, clamp_oblique);
    SETUP_NODE(Circus, circus);
    SETUP_NODE(CellularNoise, cellular_noise);
    SETUP_NODE(ClimateSimulation, climate_simulation);
    SETUP_NODE(Cloud, cloud);
    SETUP_NODE(CloudFromCsv, cloud_from_csv);
    SETUP_NODE(CloudMerge, cloud_merge);
    SETUP_NODE(CloudLattice, cloud_lattice);
    SETUP_NODE(CloudRandom, cloud_random);
    SETUP_NODE(CloudRandomDensity, cloud_random_density);
    SETUP_NODE(CloudRandomDistance, cloud_random_distance);
    SETUP_NODE(CloudRandomPowerLaw, cloud_random_power_law);
    SETUP_NODE(CloudRandomWeibull, cloud_random_weibull);
    SETUP_NODE(CloudRemapValues, cloud_remap_values);
    SETUP_NODE(CloudScale, cloud_scale);
    SETUP_NODE(CloudSDF, cloud_sdf);
    SETUP_NODE(CloudSetValues, cloud_set_values);
    SETUP_NODE(CloudShuffle, cloud_shuffle);
    SETUP_NODE(CloudToArrayInterp, cloud_to_array_interp);
    SETUP_NODE(CloudToForest, cloud_to_forest);
    SETUP_NODE(CloudToPath, cloud_to_path);
    SETUP_NODE(CloudToRocks, cloud_to_rocks);
    SETUP_NODE(CloudToVectors, cloud_to_vectors);
    SETUP_NODE(CoastalErosionDiffusion, coastal_erosion_diffusion);
    SETUP_NODE(CoastalErosionProfile, coastal_erosion_profile);
    SETUP_NODE(CoastalFetch, coastal_fetch);
    SETUP_NODE(ColorAdjust, color_adjust)
    SETUP_NODE(ColorizeBivariate, colorize_bivariate);
    SETUP_NODE(ColorizeGradient, colorize_gradient);
    SETUP_NODE(ColorizeLIC, colorize_lic);
    SETUP_NODE(ColorizeSolid, colorize_solid);
    SETUP_NODE(CombineMask, combine_mask);
    SETUP_NODE(Compare, compare);
    SETUP_NODE(Cone, cone);
    SETUP_NODE(Constant, constant);
    SETUP_NODE(Cos, cos);
    SETUP_NODE(ConvolveSVD, convolve_svd);
    SETUP_NODE(Crater, crater);
    SETUP_NODE(CraterField, crater_field);
    SETUP_NODE(Curvatures, curvatures);
    SETUP_NODE(Dendry, dendry);
    SETUP_NODE(DepositionFillHoles, deposition_fill_holes);
    SETUP_NODE(DepressionFilling, depression_filling);
    SETUP_NODE(DirectionalBlur, directional_blur);
    SETUP_NODE(DistanceShaper, distance_shaper);
    SETUP_NODE(DistanceTransform, distance_transform);
    SETUP_NODE(ExpandShrink, expand_shrink);
    SETUP_NODE(ExportAsset, export_asset);
    SETUP_NODE(ExportAsCubemap, export_as_cubemap);
    SETUP_NODE(ExportCloud, export_cloud);
    SETUP_NODE(ExportCloudToPly, export_cloud_to_ply);
    SETUP_NODE(ExportForest, export_forest);
    SETUP_NODE(ExportHeightmapStreamed, export_heightmap_streamed);
    SETUP_NODE(ExportNormalMap, export_normal_map);
    SETUP_NODE(ExportPath, export_path);
    SETUP_NODE(ExportPointsToPly, export_points_to_ply);
    SETUP_NODE(ExportRocks, export_rocks);
    SETUP_NODE(ExportScene, export_scene);
    SETUP_NODE(ExportTexture, export_texture);
    SETUP_NODE(ExportTextureStreamed, export_texture_streamed);
    SETUP_NODE(ExportTiled, export_tiled);
    SETUP_NODE(Falloff, falloff);
    SETUP_NODE(FillMaskedHoles, fill_masked_holes);
    SETUP_NODE(FillTalus, fill_talus);
    SETUP_NODE(FindCutPath, find_cut_path);
    SETUP_NODE(FlatbedCarve, flatbed_carve);
    SETUP_NODE(FlattenAroundPoints, flatten_around_points);
    SETUP_NODE(Flip, flip);
    SETUP_NODE(FloodingFromBoundaries, flooding_from_boundaries);
    SETUP_NODE(FloodingFromPoint, flooding_from_point);
    SETUP_NODE(FloodingLakeSystem, flooding_lake_system);
    SETUP_NODE(FlowFixingMST, flow_fixing_mst);
    SETUP_NODE(FlowFixingPriorityFlood, flow_fixing_priority_flood);
    SETUP_NODE(FlowSimulation, flow_simulation);
    SETUP_NODE(FlowSimulationViscous, flow_simulation_viscous);
    SETUP_NODE(FlowStream, flow_stream);
    SETUP_NODE(Fold, fold);
    SETUP_NODE(ForestProcess, forest_process);
    SETUP_NODE(GammaCorrection, gamma_correction);
    SETUP_NODE(GammaCorrectionLocal, gamma_correction_local);
    SETUP_NODE(GaussianDecay, gaussian_decay);
    SETUP_NODE(GaussianPulse, gaussian_pulse);
    SETUP_NODE(Gavoronoise, gavoronoise);
    SETUP_NODE(Gradient, gradient);
    SETUP_NODE(GradientAngle, gradient_angle);
    SETUP_NODE(GradientNorm, gradient_norm);
    SETUP_NODE(GradientTalus, gradient_talus);
    SETUP_NODE(HeightmapToKernel, heightmap_to_kernel);
    SETUP_NODE(HeightmapToMask, heightmap_to_mask);
    SETUP_NODE(HeightmapToNormalMap, heightmap_to_normal_map);
    SETUP_NODE(HeightmapToRGBA, heightmap_to_rgba);
    SETUP_NODE(HemisphereFieldFbm, hemisphere_field_fbm);
    SETUP_NODE(HydraulicBlur, hydraulic_blur);
    SETUP_NODE(HydraulicMcDonald, hydraulic_mcdonald);
    SETUP_NODE(HydraulicMise, hydraulic_mise);
    SETUP_NODE(HydraulicParticle, hydraulic_particle);
    SETUP_NODE(HydraulicProcedural, hydraulic_procedural);
    SETUP_NODE(HydraulicSchott, hydraulic_schott);
    SETUP_NODE(HydraulicVpipes, hydraulic_vpipes);
    SETUP_NODE(ImportHeightmap, import_heightmap);
    SETUP_NODE(ImportTexture, import_texture);
    SETUP_NODE(Inverse, inverse);
    SETUP_NODE(Island, island);
    SETUP_NODE(IslandChain, island_chain);
    SETUP_NODE(IslandLandMask, island_land_mask);
    SETUP_NODE(Jagged, jagged);
    SETUP_NODE(KernelCupola, kernel_cupola);
    SETUP_NODE(KernelDiskSmooth, kernel_disk_smooth);
    SETUP_NODE(KernelGabor, kernel_gabor);
    SETUP_NODE(KernelPrim, kernel_prim);
    SETUP_NODE(KmeansClustering2, kmeans_clustering2);
    SETUP_NODE(KmeansClustering3, kmeans_clustering3);
    SETUP_NODE(Kuwahara, kuwahara);
    SETUP_NODE(Laplace, laplace);
    SETUP_NODE(Lerp, lerp);
    SETUP_NODE(LevelSetCurvature, level_set_curvature);
    SETUP_NODE(LocalMetrics, local_metrics);
    SETUP_NODE(LooseSymmetry, loose_symmetry);
    SETUP_NODE(MakeBinary, make_binary);
    SETUP_NODE(MakePeriodic, make_periodic);
    SETUP_NODE(MakePeriodicStitching, make_periodic_stitching);
    SETUP_NODE(MeanShift, mean_shift);
    SETUP_NODE(Median3x3, median3x3);
    SETUP_NODE(MergeWaterDepths, merge_water_depths);
    SETUP_NODE(MixNormalMap, mix_normal_map);
    SETUP_NODE(MixTexture, mix_texture);
    SETUP_NODE(MixTextureMasked, mix_texture_masked);
    SETUP_NODE(Mixer, mixer);
    SETUP_NODE(MorphologicalOperators, morphological_operators);
    SETUP_NODE(MountainCone, mountain_cone);
    SETUP_NODE(MountainInselberg, mountain_inselberg);
    SETUP_NODE(MountainRangeRadial, mountain_range_radial);
    SETUP_NODE(MountainStump, mountain_stump);
    SETUP_NODE(MountainTibesti, mountain_tibesti);
    SETUP_NODE(Mudslide, mudslide);
    SETUP_NODE(Multisteps, multisteps);
    SETUP_NODE(NormalMapToHeightmap, normal_map_to_heightmap);
    SETUP_NODE(Paraboloid, paraboloid);
    SETUP_NODE(Path, path);
    SETUP_NODE(PathDig, path_dig);
    SETUP_NODE(PathFind, path_find);
    SETUP_NODE(PathFromCsv, path_from_csv);
    SETUP_NODE(PathNoise, path_noise);
    SETUP_NODE(PathResample, path_resample);
    SETUP_NODE(PathSDF, path_sdf);
    SETUP_NODE(PathSetValues, path_set_values);
    SETUP_NODE(PathToCloud, path_to_cloud);
    SETUP_NODE(PathToHeightmap, path_to_heightmap);
    SETUP_NODE(PathTransform, path_transform);
    SETUP_NODE(PlaceRocksProcedural, place_rocks_procedural);
    SETUP_NODE(Phasor, phasor);
    SETUP_NODE(Plateau, plateau);
    SETUP_NODE(Plates, plates);
    SETUP_NODE(PolarShape, polar_shape);
    SETUP_NODE(PolygonField, polygon_field);
    SETUP_NODE(PolygonFieldFbm, polygon_field_fbm);
    SETUP_NODE(PostProcess, post_process);
    SETUP_NODE(ProjectTalus, project_talus);
    SETUP_NODE(QuadSurface, quad_surface);
    SETUP_NODE(QuiltingBlend, quilting_blend);
    SETUP_NODE(QuiltingExpand, quilting_expand);
    SETUP_NODE(QuiltingShuffle, quilting_shuffle);
    SETUP_NODE(RadialDisplacementToXy, radial_displacement_to_xy);
    SETUP_NODE(RecastCliff, recast_cliff);
    SETUP_NODE(Recurve, recurve);
    SETUP_NODE(RecurveKura, recurve_kura);
    SETUP_NODE(RelativeDistanceFromSkeleton, relative_distance_from_skeleton);
    SETUP_NODE(Remap, remap);
    SETUP_NODE(Rescale, rescale);
    SETUP_NODE(ReverseAboveThreshold, reverse_above_theshold);
    SETUP_NODE(RidgeAccentuate, ridge_accentuate);
    SETUP_NODE(Ridgelines, ridgelines);
    SETUP_NODE(Rift, rift);
    SETUP_NODE(Rifts, rifts);
    SETUP_NODE(RockSimulation, rock_simulation);
    SETUP_NODE(RocksProcess, rocks_process);
    SETUP_NODE(RocksToHeightmap, rocks_to_heightmap);
    SETUP_NODE(Rotate, rotate);
    SETUP_NODE(RotateDisplacement, rotate_displacement);
    SETUP_NODE(Rugosity, rugosity);
    SETUP_NODE(Saturate, saturate);
    SETUP_NODE(ScanMask, scan_mask);
    SETUP_NODE(SedimentDeposition, sediment_deposition);
    SETUP_NODE(SeedForest, seed_forest);
    SETUP_NODE(SelectCurvature, select_curvature);
    SETUP_NODE(SelectMultiband3, select_multiband3);
    SETUP_NODE(SelectSlope, select_slope);
    SETUP_NODE(SelectSoil, select_soil);
    SETUP_NODE(SelectTransitions, select_transitions);
    SETUP_NODE(SelectValue, select_value);
    SETUP_NODE(SetAlpha, set_alpha);
    SETUP_NODE(SetBorders, set_borders);
    SETUP_NODE(ShatteredPeak, shattered_peak);
    SETUP_NODE(ShiftElevation, shift_elevation);
    SETUP_NODE(Skeleton, skeleton);
    SETUP_NODE(Slope, slope);
    SETUP_NODE(SmoothFill, smooth_fill);
    SETUP_NODE(SmoothFillHoles, smooth_fill_holes);
    SETUP_NODE(SmoothFillSmearPeaks, smooth_fill_smear_peaks);
    SETUP_NODE(Smoothstep, smoothstep);
    SETUP_NODE(SnowMeltingMap, snow_melting_map);
    SETUP_NODE(SnowSimulation, snow_simulation);
    SETUP_NODE(Snowpack, snowpack);
    SETUP_NODE(SpectralEqualizer, spectral_equalizer);
    SETUP_NODE(Stamping, stamping);
    SETUP_NODE(Step, step);
    SETUP_NODE(Strata, strata);
    SETUP_NODE(StrataCells, strata_cells);
    SETUP_NODE(StrataPlates, strata_plates);
    SETUP_NODE(StrataTerrace, strata_terrace);
    SETUP_NODE(TerrainTexture, terrain_texture);
    SETUP_NODE(TextureAdvectionParticle, texture_advection_particle);
    SETUP_NODE(TextureQuiltingExpand, texture_quilting_expand);
    SETUP_NODE(TextureQuiltingShuffle, texture_quilting_shuffle);
    SETUP_NODE(TextureSelectColor, texture_select_color);
    SETUP_NODE(TextureSplitChannels, texture_split_channels);
    SETUP_NODE(TextureToHeightmap, texture_to_heightmap);
    SETUP_NODE(TextureUvChecker, texture_uv_checker);
    SETUP_NODE(TextureTransform, texture_transform);
    SETUP_NODE(Transfer, transfer);
    SETUP_NODE(Translate, translate);
    SETUP_NODE(Thermal, thermal);
    SETUP_NODE(ThermalFlatten, thermal_flatten);
    SETUP_NODE(ThermalScree, thermal_scree);
    SETUP_NODE(ValleyFill, valley_fill);
    SETUP_NODE(ValleyHead, valley_head);
    SETUP_NODE(ValleyWidth, valley_width);
    SETUP_NODE(Volcano, volcano);
    SETUP_NODE(Warp, warp);
    SETUP_NODE(WaterDepthDryOut, water_depth_dry_out);
    SETUP_NODE(WaterDepthFromMask, water_depth_from_mask);
    SETUP_NODE(WaterElevationFromDepth, water_elevation_from_depth);
    SETUP_NODE(WaterMask, water_mask);
    SETUP_NODE(WatershedRidge, watershed_ridge);
    SETUP_NODE(WaveDune, wave_dune);
    SETUP_NODE(WaveletNoise, wavelet_noise);
    SETUP_NODE(WaveSine, wave_sine);
    SETUP_NODE(WaveSquare, wave_square);
    SETUP_NODE(WaveTriangular, wave_triangular);
    SETUP_NODE(White, white);
    SETUP_NODE(WhiteDensityMap, white_density_map);
    SETUP_NODE(WhiteSparse, white_sparse);
    SETUP_NODE(WindSimulation, wind_simulation);
    SETUP_NODE(Zoom, zoom);
#endif
  default:
    throw std::invalid_argument("Unknown node type in node_factory: " + node_type);
  }

  return sptr;
}

} // namespace hesiod

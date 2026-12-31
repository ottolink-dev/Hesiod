/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */

// One line glyph per node type, drawn on a 16 x 16 grid.
//
// The drawings are written in a small path language (see node_icons.cpp for
// the reader) rather than shipped as artwork: they take the color of the place
// they are drawn in, stay sharp at every interface scale, and a new node gets
// its glyph by adding one line here.
//
//   M x y            start a stroke            L x y ...       line to
//   H x / V y        horizontal / vertical     C ... / Q ...   Bezier curves
//   Z                close                     O cx cy r       circle
//   E cx cy rx ry    ellipse                   R x y w h r     rounded rectangle
//   U cx cy r a b    arc, as a new stroke      A cx cy r a b   arc, continuing
//                    (degrees, clockwise from three o'clock)
//   D cx cy r        solid dot                 K x y a n       arrow head at x y,
//                                                              pointing a, arms n
//   ~ soft strokes   ! plain strokes (default) # solid shapes  % soft shapes
//   T cx cy s        draw what follows at scale s around cx cy
//   @name            a shared part from the first table
//   =Name            (alone) the same drawing as another entry
//
// Soft strokes and soft dots of one group should not overlap: they are drawn
// one after the other and the overlap would come out darker.
//
// Nodes of one family share a motif and differ in one detail, so a list reads
// as a family and a node is still found by its own mark.

#include "hesiod/gui/widgets/node_widgets/node_icons.hpp"

namespace hesiod
{

// clang-format off

const NodeIconDef node_icon_parts[] = {
    {"drop", "M8 1.8 C6.2 4.6 3.8 7.2 3.8 9.9 C3.8 12.3 5.6 14.2 8 14.2 C10.4 14.2 12.2 12.3 12.2 9.9 C12.2 7.2 9.8 4.6 8 1.8 Z"},
    {"peak", "M1.5 13 L6 4.5 L8.6 9 L10.4 6.5 L14.5 13"},
    {"mount", "M1.5 13 L8 3 L14.5 13"},
    {"hill", "M1.5 12.5 C4.5 12.5 5 5 8 5 C11 5 11.5 12.5 14.5 12.5"},
    {"box", "R2 2 12 12 2.5"},
    {"axes", "M2.5 2 V13.5 H14"},
    {"hex", "M8 2 L13.2 5 V11 L8 14 L2.8 11 V5 Z"},
    {"tree", "M8 1.8 L11.4 6.6 H9.8 L13 11.4 H3 L6.2 6.6 H4.6 Z M8 11.4 V14.4"},
    {"rocko", "M3.5 13 L2 8.5 L5.5 3.5 L11 4.2 L14 9.5 L12.2 13 Z"},
    {"rock", "@rocko M5.5 3.5 L7.8 8.6 L14 9.5 M7.8 8.6 L6 13"},
    {"spark", "M8 2 C8 6 10 8 14 8 C10 8 8 10 8 14 C8 10 6 8 2 8 C6 8 8 6 8 2 Z"},
    {"flake", "M8 1.5 V14.5 M2.4 4.75 L13.6 11.25 M2.4 11.25 L13.6 4.75"},
    {"out", "M10.6 5.4 L14.2 1.8 K14.2 1.8 -45 3"},
    {"in", "M14.2 1.8 L10.6 5.4 K10.6 5.4 135 3"},
    {"peaks", "M1.5 13.5 L5.2 6.5 L7.4 10 L9 8 L12.2 13.5"},
    {"tile", "R1.5 5.5 9.5 9 1.8 M6.25 5.5 V14.5 M1.5 10 H11"},
    {"quilt", "R2 2 12 12 2.5 M8 2 L6.5 5 L9.5 8 L6.5 11 L8 14"},
    {"path", "M2.5 12.5 L6 5 L10 10.5 L13.5 3.5 D2.5 12.5 1.2 D13.5 3.5 1.2"},
    {"cloud", "D3.5 4.5 1.1 D11.5 3.5 1.1 D7.5 8 1.1 D3.5 12 1.1 D12 11.5 1.1"},
    {"mask", "O8 8 5.8 # M8 2.2 A8 8 5.8 -90 90 Z !"},
    {"cube", "@hex M8 8 V14 M8 8 L2.8 5 M8 8 L13.2 5"},
    {"wave", "M1.5 8 C3.5 6 5.5 10 8 8 C10.5 6 12.5 10 14.5 8"},
    {"star", "M8 2 L9.7 6.1 L14 6.5 L10.7 9.4 L11.7 13.7 L8 11.4 L4.3 13.7 L5.3 9.4 L2 6.5 L6.3 6.1 Z"},
};

const NodeIconDef node_icon_drawings[] = {
    // --- The categories themselves, as the palette's rail draws them. Written
    // with a trailing slash: a category and a node can share a name ("Debug").
    {"Biomes/", "M8 2 C12.5 2 14 5.5 14 9 C14 12.5 11.5 14 8 14 C4.5 14 2 12.5 2 9 C2 5.5 3.5 2 8 2 Z M4.5 11.5 C6.5 8.5 9.5 7 12.5 5.5"},
    {"Boundaries/", "M2 5.5 V2 H5.5 M10.5 2 H14 V5.5 M14 10.5 V14 H10.5 M5.5 14 H2 V10.5"},
    {"Bridges/", "M1.5 5.5 H14.5 M3 14 C3 7.5 13 7.5 13 14"},
    {"Converter/", "M2 5.5 H14 K14 5.5 0 2.8 M14 10.5 H2 K2 10.5 180 2.8"},
    {"Debug/", "O8 8 4 M8 1.5 V6 M8 10 V14.5 M1.5 8 H6 M10 8 H14.5"},
    {"Erosion/", "D3.5 5 1.1 D11.6 6.8 1.1 D6.8 12 1.1 D9.6 9.6 1.1 D4.2 8.8 1.1"},
    {"Export/", "M2 10 V14 H14 V10 M8 10.5 V2 K8 2 -90 3.4"},
    {"Favorite/", "@star"},
    {"Filter/", "M2 3.5 H14 L9.5 8.5 V13.5 L6.5 11.8 V8.5 Z"},
    {"Flora/", "M8 2 Q13.5 8 8 13 Q2.5 8 8 2 Z M8 7 V14.5"},
    {"Geometry/", "@cube"},
    {"Graph IO/", "R5 4 6 8 1.6 M1.5 8 H5 M11 8 H14.5"},
    {"Hydrology/", "T8 5.8 1 @wave T8 10.2 1 @wave"},
    {"Math/", "M8 2.5 V13.5 M2.5 8 H13.5"},
    {"Operator/", "O5.8 8 4.2 O10.2 8 4.2"},
    {"Primitive/", "O5.6 5.6 3.6 R7.4 7.4 6.6 6.6 .6"},
    {"Rock/", "@rock"},
    {"Routing/", "M3 8 C8 8 8 3.5 13 3.5 M3 8 C8 8 8 12.5 13 12.5 D3 8 1.2 D13 3.5 1.2 D13 12.5 1.2"},
    {"Terrain Features/", "M1.5 13.5 L6 4.5 L8.4 9.5 L10.8 3 L14.5 13.5"},
    {"Texture/", "R2 2 12 12 1 M8 2 V14 M2 8 H14"},
    {"WIP/", "D3.4 8 1.3 D8 8 1.3 D12.6 8 1.3"},

    // --- Biomes
    {"ClimateSimulation", "M2 8.5 H14 M4.5 8.5 C4.5 6.2 6.1 4.8 8 4.8 C9.9 4.8 11.5 6.2 11.5 8.5 M8 2.2 V3.6 M3.6 4.1 L4.6 5.1 M12.4 4.1 L11.4 5.1 D5 11.5 0.9 D8 12.8 0.9 D11 11.5 0.9"},
    {"WindSimulation", "M2 5.5 H10.5 C12 5.5 13 4.5 13 3.5 C13 2.5 12 2 11 2 M2 8.5 H12.5 C13.8 8.5 14.5 9.3 14.5 10.3 C14.5 11.3 13.7 12 12.5 12 M2 11.5 H8.5 C9.7 11.5 10.5 12.2 10.5 13.2 C10.5 14 9.8 14.5 9 14.5"},

    // --- Boundaries
    {"Falloff", "D8 8 2 ~ O8 8 4.2 O8 8 6.3"},
    {"SetBorders", "R2 2 12 12 2.5 R5 5 6 6 1.2 % R2 2 12 12 2.5 R5 5 6 6 1.2"},

    // --- Bridges
    {"BlenderBridge", "M1.5 5.5 H14.5 M3.5 13.5 C3.5 8.2 12.5 8.2 12.5 13.5 ~ M8 5.5 V9.5"},
    {"HoudiniBridge", "M1.5 5.5 H14.5 M3.5 13.5 C3.5 8.2 12.5 8.2 12.5 13.5 ~ M8 5.5 V9.5"},

    // --- Converter
    {"HeightmapToKernel", "@box D6 6 1 D10 6 1 D6 10 1 D10 10 1"},
    {"HeightmapToMask", "@mask"},
    {"HeightmapToNormalMap", "M2 12.5 C5 9 11 9 14 12.5 M8 9.8 V3 K8 3 -90 3.2"},
    {"HeightmapToRGBA", "O8 5.6 3.4 O5.4 10 3.4 O10.6 10 3.4"},

    // --- Debug
    {"Compare", "R2 3 12 10 2 M8 1.5 V14.5 ~ M5.8 6.5 L4.3 8 L5.8 9.5 M10.2 6.5 L11.7 8 L10.2 9.5"},
    {"Debug", "R5.2 5 5.6 8.4 2.8 M6.2 5.2 L4.8 2.8 M9.8 5.2 L11.2 2.8 M5.2 8 L2.6 6.8 M5.2 10.4 H2.4 M10.8 8 L13.4 6.8 M10.8 10.4 H13.6"},
    {"Preview", "M1.5 8 C4 3.8 12 3.8 14.5 8 C12 12.2 4 12.2 1.5 8 Z O8 8 2.1"},

    // --- Erosion
    {"Erosion/Deposition", "D5 4 1 D10.5 5.5 1 D7.5 8.5 1 M1.5 12.5 C5 10.5 11 14.5 14.5 12.5"},
    {"Erosion/Hydraulic", "@drop"},
    {"Erosion/Stratify", "M8 2 L14 5 L8 8 L2 5 Z M2 8 L8 11 L14 8 M2 11 L8 14 L14 11"},
    {"Erosion/Water", "T8 6 1 @wave T8 10.5 1 @wave"},
    {"DepositionFillHoles", "M1.5 4.5 L5 11.5 L8 6 L11 11.5 L14.5 4.5 D5 7.6 1 D11 7.6 1"},
    {"DepressionFilling", "M1.5 4.5 C4.5 4.5 4 12 8 12 C12 12 11.5 4.5 14.5 4.5 ~ M4.4 7.5 H11.6"},
    {"Thermal", "M1.5 13.5 L7 3 L9.5 8 D11 10.5 .9 D13.2 13 .9 D9.6 13 .9"},
    {"ThermalFlatten", "M1.5 13 L5.5 6.5 H10.5 L14.5 13 ~ M5.5 6.5 L8 2.5 L10.5 6.5"},
    {"ThermalScree", "M2 13.5 V3 H6 V7.5 L14 13.5 ~ M6 7.5 V13.5"},
    {"ValleyFill", "M1.5 3.5 L8 12.5 L14.5 3.5 M4.8 8 H11.2 % M4.8 8 H11.2 L8 12.5 Z"},
    {"HydraulicMise", "T8 6.2 .7 @drop T8 8 1 M1.5 13.5 C5 13.5 6 12.2 8 12.2 C10 12.2 11 13.5 14.5 13.5"},
    {"HydraulicParticle", "T6.2 7.4 .8 @drop T8 8 1 D12 5.5 .8 D13.4 9.2 .8 D11.6 12.8 .8"},
    {"HydraulicStreamLog", "M4 2 C2 6 9 6 8 9.5 C7.3 12 10 13 13 14 M13 4 C12.5 6.5 10 7.5 8.3 8.3"},
    {"Rifts", "M4 2 L3 6 L5 9 L3.5 14 M9 2 L8 6 L10 9 L8.5 14 ~ M13.5 2 L12.5 6 L14 9 L13 14"},
    {"Strata", "@mount ~ M3.9 9.5 H12.1 M5.9 6.4 H10.1"},
    {"StrataCells", "@hex ~ M2.8 7 H13.2 M2.8 9.5 H13.2"},
    {"StrataPlates", "M2 5.5 L11 2.5 L14 4.5 L5 7.5 Z M2 9 L5 11 L14 8 M2 12.5 L5 14.5 L14 11.5"},
    {"StrataTerrace", "M1.5 13.5 H5 V10 H8.5 V6.5 H12 V3 H14.5"},
    {"CoastalErosionDiffusion", "M9.5 14 V4.5 H14.5 M1.5 9 C2.8 7.6 4.2 7.6 5.5 9 C6.4 10 7.2 10.2 8 9.8 ~ M1.5 12.6 C2.8 11.2 4.2 11.2 5.5 12.6 C6.4 13.6 7.2 13.8 8 13.4"},
    {"CoastalErosionProfile", "M1.5 12.8 H5.5 C9 12.8 10 5 14.5 5 ~ M1.5 9.4 H8"},

    // --- Export
    {"ExportAsset", "T6 10 .7 @cube T8 8 1 @out"},
    {"ExportCloud", "D2.8 8 .95 D7.2 6.8 .95 D4.6 11 .95 D9 11.4 .95 D5.8 14 .95 @out"},
    {"ExportCloudToPly", "~ M2.8 13.5 L5.2 7.5 L9.6 11.5 Z ! D2.8 13.5 1 D5.2 7.5 1 D9.6 11.5 1 D9 6 1 @out"},
    {"ExportForest", "T6 9.6 .7 @tree T8 8 1 @out"},
    {"ExportHeightmap", "@peaks @out"},
    {"ExportHeightmapStreamed", "@peaks @out ~ D2.3 3 .8 D5 3 .8 D7.7 3 .8"},
    {"ExportNormalMap", "M1.5 13.5 C4 11 8 11 10.5 13.5 M6 11.6 V6.2 K6 6.2 -90 2.6 @out"},
    {"ExportPath", "M2.2 13 L5 7.5 L9.2 11.5 D2.2 13 1.1 D5 7.5 1.1 D9.2 11.5 1.1 @out"},
    {"ExportPointsToPly", "D3 7.5 1 D8.5 7.5 1 D3 13 1 D8.5 13 1 ~ M3 13 L8.5 7.5 @out"},
    {"ExportRocks", "T6 9.8 .7 @rock T8 8 1 @out"},
    {"ExportTexture", "@tile @out"},
    {"ExportTextureStreamed", "@tile @out ~ D2.3 3 .8 D5 3 .8 D7.7 3 .8"},
    {"ExportTiled", "R1.5 5.2 4.2 4.2 1 R6.8 5.2 4.2 4.2 1 R1.5 10.3 4.2 4.2 1 R6.8 10.3 4.2 4.2 1 @out"},
    {"ExtractRiverNetwork", "M8 14 L8 9 M8 9 L4 5 M8 9 L12 5 M4 5 L2.5 2.5 M4 5 L5.5 2.5 D8 14 1.1 D8 9 1.1 D4 5 1.1 D12 5 1.1 D2.5 2.5 0.9 D5.5 2.5 0.9"},
    {"ImportHeightmap", "@peaks @in"},
    {"ImportTexture", "@tile @in"},

    // --- Filter
    {"Filter/Advanced Filters", "M2 3 H11 L8 7 V12.5 L5 11 V7 Z M12 9.5 V14 M9.8 11.75 H14.2"},
    {"Filter/Range", "M5 2.5 H11 M5 13.5 H11 M8 2.5 V13.5 K8 2.5 -90 3 K8 13.5 90 3"},
    {"Filter/Recast", "~ M1.5 12 C5 12 6 5 14.5 4 ! M1.5 12 L7 10.5 L8.5 5 L14.5 4"},
    {"Filter/Recurve", "=Recurve"},
    {"Filter/Smoothing", "=SmoothCpulse"},
    {"PostProcess", "@spark"},
    {"ProjectTalus", "M2 13.5 H14 M2 13.5 L12 4 ~ U2 13.5 6.5 -43 0"},
    {"SpectralEqualizer", "M4 2.5 V13.5 M8 2.5 V13.5 M12 2.5 V13.5 D4 9.5 1.6 D8 5 1.6 D12 10.8 1.6"},
    {"FillTalus", "M2 4 V13.5 H14 Z % M2 4 V13.5 H14 Z"},
    {"RidgeAccentuate", "M1.5 13.5 L8 5 L14.5 13.5 ~ M8 3 V1.5 M5.4 4.4 L4.2 3 M10.6 4.4 L11.8 3"},
    {"Clamp", "~ M1.5 4 H14.5 M1.5 12 H14.5 ! M2 12 H5 L11 4 H14"},
    {"ClampOblique", "~ M1.5 6.2 L14.5 2.5 M1.5 13.5 L14.5 9.8 ! M2 13.3 L5 12.5 L10.5 3.6 L14 2.7"},
    {"Remap", "M3 2.5 V13.5 M13 5.5 V10.5 ~ M3 2.5 L13 5.5 M3 13.5 L13 10.5"},
    {"Rescale", "M2.5 13.5 L13.5 2.5 K13.5 2.5 -45 3.6 K2.5 13.5 135 3.6"},
    {"ShiftElevation", "~ M2 13 H14 ! M2 5.5 H14 M8 12.8 V8.2 K8 8.2 -90 3"},
    {"ExpandShrink", "R5.5 5.5 5 5 1.2 M2 2 L4.4 4.4 M14 2 L11.6 4.4 M2 14 L4.4 11.6 M14 14 L11.6 11.6"},
    {"Fold", "M2 12 L8 4 L14 12 ~ M2 4 L8 12 L14 4"},
    {"Jagged", "M1.5 12 L4 5 L5.5 9.5 L8 3 L9.5 9 L12 5.5 L14.5 12"},
    {"RecastCliff", "M1.5 13 L5.5 11.5 L7 4 L14.5 2.8"},
    {"Gain", "~ @axes ! M2.5 13.5 C8 13.5 8 2.5 14 2.5"},
    {"GammaCorrection", "~ @axes ! M2.5 13.5 C3.5 6 8 3 14 2.5"},
    {"GammaCorrectionLocal", "~ @axes ! M2.5 13.5 C3.5 6 8 3 14 2.5 D10.5 9.8 1.3"},
    {"Plateau", "~ @axes ! M2.5 13.5 C5 13.5 5.5 5 8.5 5 H14"},
    {"Recurve", "M2.5 13 C6 13 10 3 13.5 3 ~ M2.5 13 H7 M13.5 3 H9 ! D7 13 1.1 D9 3 1.1"},
    {"RecurveKura", "~ @axes ! M2.5 13.5 C4 13.5 4.5 4 7 4 C10.5 4 11 13.5 14 13.5"},
    {"ReverseAboveThreshold", "M2 13.5 L5.5 6.5 L8 10.5 L10.5 6.5 L14 13.5 ~ M5.5 6.5 L8 2.5 L10.5 6.5 M1.5 6.5 H14.5"},
    {"Saturate", "~ @axes ! M2.5 12 H5.5 L11 4 H14"},
    {"DirectionalBlur", "M2.5 9.5 L9.5 2.5 M4 13 L13 4 ~ M9 13.5 L13.5 9"},
    {"Laplace", "M8 3 L13.5 13 H2.5 Z"},
    {"Median3x3", "R2 2 12 12 1.5 M6 2 V14 M10 2 V14 M2 6 H14 M2 10 H14 # R6 6 4 4 0"},
    {"SmoothCpulse", "~ M1.5 9 L3.5 5.5 L5.5 10 L8 4.5 L10.5 10.5 L12.5 6 L14.5 9 ! M1.5 8.5 C4.5 6 6.5 6 8 7.5 C9.5 9 11.5 9 14.5 7.5"},
    {"SmoothFill", "~ M1.5 4 L8 13 L14.5 4 ! M3.2 6.4 C6 10 10 10 12.8 6.4"},
    {"SmoothFillHoles", "~ M1.5 5 H4 L6 11 L8 5 L10 11 L12 5 H14.5 ! M4.6 6.8 C5.5 8.4 6.5 8.4 7.4 6.8 M8.6 6.8 C9.5 8.4 10.5 8.4 11.4 6.8"},
    {"SmoothFillSmearPeaks", "~ M1.5 13 L5 4 L8 10 L11 4 L14.5 13 ! M3.4 8.2 C4.6 6.2 5.6 6.2 6.6 7.6 M9.4 7.6 C10.4 6.2 11.4 6.2 12.6 8.2"},

    // --- Flora
    {"CloudToForest", "T10 8 .82 @tree T8 8 1 D2.5 5 1 D3.6 10.5 1"},
    {"ForestProcess", "T5.2 9 .62 @tree T11 7.2 .7 @tree"},
    {"SeedForest", "M8 14.5 V7.6 M8 9.6 C8 6.8 5.4 5.6 2.6 6 C3 8.8 5.4 10 8 9.6 M8 7.6 C8 4.6 10.6 3 13.4 3.4 C13 6.2 10.6 7.6 8 7.6"},

    // --- Geometry
    {"Geometry/Cloud", "@cloud"},
    {"Geometry/Path", "@path"},
    {"Cloud", "D4 4.5 1.1 D11.5 4 1.1 D4.5 12 1.1 D11 11 1.1 O11 11 2.9"},
    {"CloudFromCsv", "R2 2.5 12 11 2 M2 6.3 H14 M6.5 2.5 V13.5 D10.2 8.6 .9 D10.2 11.2 .9"},
    {"CloudLattice", "D3.5 3.5 1.1 D8 3.5 1.1 D12.5 3.5 1.1 D3.5 8 1.1 D8 8 1.1 D12.5 8 1.1 D3.5 12.5 1.1 D8 12.5 1.1 D12.5 12.5 1.1"},
    {"CloudMerge", "D3.5 4.5 1.1 D7 10.5 1.1 D11.5 4 1.1 ~ D4 12 1.1 D9 6.5 1.1 D12.5 11 1.1"},
    {"CloudRandom", "D3 3.5 1 D9.5 2.8 1 D13 7 1 D6 7.5 1 D3.5 12.5 1 D10.5 12 1"},
    {"CloudRandomDensity", "D2.5 3 .9 D3 7 .9 D2.5 11 .9 D5.5 5 .9 D5.5 9.5 .9 D5 13 .9 D9 4 .9 D9.5 11 .9 D13 7.5 .9"},
    {"CloudRandomDistance", "D4.5 5 1 D11.5 6 1 D7 12 1 ~ O4.5 5 2.8 O11.5 6 2.8 O7 12 2.8"},
    {"CloudRandomPowerLaw", "~ M2 2.5 C2.5 10 6 13 14 13.5 ! D5 4 1 D8 7.5 1 D11.5 5 1 D12 10 1"},
    {"CloudRandomWeibull", "~ M1.5 13.5 C3 13.5 3.5 6 5.5 6 C8.5 6 9 13.5 14.5 13.5 ! D4 3 1 D9 3.5 1 D12.5 7 1 D11.5 10.5 1"},
    {"CloudRemapValues", "D3.5 11.5 .8 D7.6 8 1.4 D12 4.2 2"},
    {"CloudSDF", "D5.5 6 1.1 D10.5 10 1.1 ~ M5.5 2.5 C9 2.5 9 6.5 10.5 6.5 C13 6.5 14 8.5 14 10 C14 12 12.5 13.5 10.5 13.5 C7 13.5 7 9.5 5.5 9.5 C3.5 9.5 2 8 2 6 C2 4 3.5 2.5 5.5 2.5 Z"},
    {"CloudScale", "D3.5 12.5 1.1 D7 9 1.1 D3.5 6 1.1 M9.5 6.5 L13.5 2.5 K13.5 2.5 -45 3"},
    {"CloudSetValues", "D4 4.5 1.1 D8 4.5 1.1 D12 4.5 1.1 M2.5 9 H13.5 M2.5 12.5 H13.5"},
    {"CloudShuffle", "M2 5 H4.5 C8 5 8 11 11.5 11 H14 K14 11 0 2.6 M2 11 H4.5 C5.6 11 6.3 10.3 6.9 9.4 M9.1 6.6 C9.7 5.7 10.4 5 11.5 5 H14 K14 5 0 2.6"},
    {"CloudToArrayInterp", "M1.5 10 C4 4 6 4 8 8 C10 12 12 12 14.5 5 D4.3 5.9 1.2 D8 8 1.2 D12.5 9.4 1.2"},
    {"CloudToPath", "M3 12 L6 4.5 L10.5 10.5 L13 4 ~ D3 12 1.3 D6 4.5 1.3 D10.5 10.5 1.3 D13 4 1.3"},
    {"CloudToVectors", "D3.5 12.5 1.1 M3.5 12.5 L7.8 8.2 K7.8 8.2 -45 2.6 D9 13 1.1 M9 13 L13.3 8.7 K13.3 8.7 -45 2.6 D4.5 6 1.1 M4.5 6 L8.8 1.8 K8.8 1.8 -45 2.6"},
    {"FlattenAroundPoints", "M1.5 12.5 C3.5 12.5 4 8 5.5 8 H10.5 C12 8 12.5 12.5 14.5 12.5 D8 4.2 1.3"},
    {"FindCutPath", "~ @box ! M7 2 L9 6 L6.5 9.5 L9 14"},
    {"Path", "@path D6 5 1.2 D10 10.5 1.2"},
    {"PathDig", "M1.5 5.5 H5 L6 11.5 H10 L11 5.5 H14.5 ~ M8 1.8 V8 K8 8 90 2.6"},
    {"PathFind", "D3 13 1.3 O12.5 3.5 2 M3 13 C3.5 6.5 10 12 11.3 5.2"},
    {"PathFromCsv", "R2 2.5 12 11 2 M2 6.3 H14 M4 12 L7 8.5 L9.5 11 L12 8"},
    {"PathNoise", "~ M2 12 L14 4 ! M2 12 L4.5 8.8 L6 11 L8.2 6.6 L9.8 8.6 L11.6 4.2 L14 4"},
    {"PathResample", "M2 12.5 L14 3.5 D2 12.5 1.1 D6 9.5 1.1 D10 6.5 1.1 D14 3.5 1.1"},
    {"PathSDF", "M3.5 10.5 C6 4 10 12 12.5 5.5 ~ M2 7.5 C5 .5 9.5 8.5 11.5 2.5 M4.6 13.5 C7 7.5 11 15.5 14 8.5"},
    {"PathSetValues", "M2.5 7 L6 2.5 L10 5.5 L13.5 2 D2.5 7 1.1 D13.5 2 1.1 M2.5 10 H13.5 M2.5 13.5 H13.5"},
    {"PathToCloud", "~ M3 12 L6 4.5 L10.5 10.5 L13 4 ! D3 12 1.3 D6 4.5 1.3 D10.5 10.5 1.3 D13 4 1.3"},
    {"PathToHeightmap", "@box M4.5 11 L7 6 L9.5 9.5 L11.5 5"},
    {"PathTransform", "~ M2 11.5 L6 5.5 L10 9.5 ! M5 13.5 L8 6.5 L13.5 9 D5 13.5 1.1 D13.5 9 1.1"},

    // --- Graph IO
    {"NodeIn", "R8.5 3 5.5 10 1.6 M1.5 8 H10.5 K10.5 8 0 2.6"},
    {"NodeOut", "R2 3 5.5 10 1.6 M5.5 8 H14.5 K14.5 8 0 2.6"},
    {"TerrainMerge", "M2 3.5 C6 3.5 6 8 9 8 M2 12.5 C6 12.5 6 8 9 8 H14.5 K14.5 8 0 2.6"},

    // --- Hydrology
    {"FlatbedCarve", "M1.5 4.5 H4 L5.5 11.5 H10.5 L12 4.5 H14.5 ~ M5 8 H11"},
    {"FloodingFromBoundaries", "M1.5 6.5 H5.5 K5.5 6.5 0 2.8 M14.5 6.5 H10.5 K10.5 6.5 180 2.8 ~ T8 12.5 1 @wave"},
    {"FloodingFromPoint", "D8 3.2 1.3 M8 5.6 V7.2 E8 11 6 2.7 ~ E8 11 2.7 1.1"},
    {"FloodingLakeSystem", "E5 5.5 3.3 2.3 E10.5 10.8 3.9 2.6 ~ M7.2 7.4 L8.3 8.6"},
    {"FloodingUniformLevel", "M1.5 13.5 L5.5 5 L8.5 11 L11 7 L14.5 13.5 ~ M1.5 10 H14.5"},
    {"FlowSimulation", "M2 5 C5 2.5 7 7.5 10 5 L13.5 5 K13.5 5 0 2.8 ~ M2 11 C5 8.5 7 13.5 10 11 L13.5 11 K13.5 11 0 2.8"},
    {"MergeWaterDepths", "T5.6 8 .7 @drop T10.4 8 .7 @drop"},
    {"SnowMeltingMap", "T5.8 6 .62 @flake T11.4 11 .45 @drop"},
    {"Snowpack", "T8 4.2 .5 @flake T8 8 1 M1.5 11.5 C4.5 11.5 5.5 9.8 8 9.8 C10.5 9.8 11.5 11.5 14.5 11.5 ~ M1.5 14.2 H14.5"},
    {"WaterDepthDryOut", "~ @drop ! T8 9.8 .46 @drop"},
    {"WaterDepthFromMask", "T5.2 8 .56 @mask T11.6 8 .5 @drop"},
    {"WaterElevationFromDepth", "T8 11.5 1 @wave T8 8 1 M8 8.5 V2.5 K8 2.5 -90 3.2"},
    {"WaterMask", "# @drop"},

    // --- Math
    {"Math/Base", "M2.5 8 H7.5 M5 5.5 V10.5 M9.5 6.2 H13.5 M9.5 9.8 H13.5"},
    {"Math/Convolution", "=ConvolveSVD"},
    {"Math/Gradient", "=Gradient"},
    {"RadialDisplacementToXy", "~ O8 8 5.8 ! M8 8 H13.8 M8 8 V2.2 M8 8 L12.1 3.9 D8 8 1.1"},
    {"RotateDisplacement", "U8 8 5.8 -60 250 K6 2.5 -20 3 M5.6 10.4 L10 6 K10 6 -45 2.8"},
    {"Abs", "M2.5 2.5 V13.5 M13.5 2.5 V13.5 M5.5 5.5 L10.5 10.5 M10.5 5.5 L5.5 10.5"},
    {"AbsSmooth", "M2.5 2.5 V13.5 M13.5 2.5 V13.5 M5.2 5.5 C5.8 11 10.2 11 10.8 5.5"},
    {"Cos", "~ M1.5 8 H14.5 ! M1.5 4 C4 4 4.5 12 8 12 C11.5 12 12 4 14.5 4"},
    {"GaussianDecay", "~ @axes ! M2.5 3.5 C4.5 11 8 13 14 13.2"},
    {"Inverse", "M5 13 V3 K5 3 -90 3.2 M11 3 V13 K11 13 90 3.2"},
    {"Lerp", "M4.2 11.8 L11.8 4.2 O3 13 1.6 O13 3 1.6 D8 8 1.4"},
    {"Smoothstep", "~ @axes ! M2.5 13.5 H5 C8.5 13.5 8 3 11.5 3 H14"},
    {"ConvolveSVD", "@box M8 5 V11 M5.4 6.5 L10.6 9.5 M5.4 9.5 L10.6 6.5"},
    {"Gradient", "M2.5 3 H13.5 L8 13.5 Z"},
    {"GradientAngle", "M2.5 13 H13.5 M2.5 13 L11.5 4 ~ U2.5 13 6 -45 0"},
    {"GradientNorm", "M2.5 2.5 V13.5 M13.5 2.5 V13.5 M5.3 5.5 H10.7 L8 11 Z"},
    {"GradientTalus", "M2 13.5 H14 M2 13.5 L14 7 M10.8 2.2 H14.4 L12.6 5.6 Z"},

    // --- Operator
    {"Operator/Blend", "=Blend"},
    {"Operator/Tiling", "R2 2 5.3 5.3 1.2 R8.7 2 5.3 5.3 1.2 R2 8.7 5.3 5.3 1.2 R8.7 8.7 5.3 5.3 1.2"},
    {"Operator/Resynthesis", "R2 2 5.5 5.5 1.2 R8.5 8.5 5.5 5.5 1.2 % R8.5 2 5.5 5.5 1.2 R2 8.5 5.5 5.5 1.2"},
    {"Operator/Transform", "=Translate"},
    {"Blend", "R2 2 8.5 8.5 2 R5.5 5.5 8.5 8.5 2"},
    {"Blend3", "R2 2 7 7 1.6 R4.5 4.5 7 7 1.6 R7 7 7 7 1.6"},
    {"BlendPoissonBf", "R2 2 8.5 8.5 2 R5.5 5.5 8.5 8.5 2 % R5.5 5.5 5 5 0"},
    {"Mixer", "M4 2.5 V13.5 M8 2.5 V13.5 M12 2.5 V13.5 M2.5 5 H5.5 M6.5 10.5 H9.5 M10.5 7 H13.5"},
    {"Transfer", "O4 11 2.3 O12 11 2.3 M4 7 C4 2.5 12 2.5 12 7 K12 7 90 2.8"},
    {"MakePeriodic", "@box M5 8 H11 K11 8 0 2.6 K5 8 180 2.6"},
    {"Flip", "~ M8 1.5 V14.5 ! M6 4.5 V11.5 H2 Z ~ M10 4.5 V11.5 H14 Z"},
    {"LooseSymmetry", "~ M8 1.5 V14.5 ! M6 4.5 V11.5 H2 Z M10 6.5 V11.5 H13 Z"},
    {"Rotate", "U8 8 5.6 -60 250 K6.1 2.7 -20 3.2"},
    {"Translate", "M8 2 V14 M2 8 H14 K8 2 -90 2.6 K8 14 90 2.6 K2 8 180 2.6 K14 8 0 2.6"},
    {"Warp", "M2 5.5 C6 3.5 10 7.5 14 5.5 M2 10.5 C6 8.5 10 12.5 14 10.5 M5.5 2 C4 6 7 10 5.5 14 M10.5 2 C9 6 12 10 10.5 14"},
    {"Zoom", "O7 7 4.6 M10.4 10.4 L14 14 M7 5 V9 M5 7 H9"},
    {"FillMaskedHoles", "@box % O8 8 3.6"},

    // --- Primitive
    {"Primitive/Authoring", "=Brush"},
    {"Primitive/Coherent", "=CoherentNoise"},
    {"Primitive/Function", "~ @axes ! M2.5 9 C5 1.5 7 1.5 8.5 7.5 C10 13.5 12 12.5 14 8"},
    {"Primitive/Geological", "@peak"},
    {"Primitive/Kernel", "=KernelPrim"},
    {"Primitive/Random", "R2 2 12 12 3 D5.3 5.3 1.1 D10.7 10.7 1.1 D8 8 1.1"},
    {"Brush", "M13.8 2.2 L8.2 7.8 M6.8 7.4 C5 7.4 3.8 8.8 3.8 10.6 C3.8 12.2 3 13.2 2 13.6 C5.2 14.6 8.6 13 8.6 9.2 Z"},
    {"Ridgelines", "M2 13.5 L6 8 L8 2.5 M6 8 L11 9.5 L14 13.5 D6 8 1.2"},
    {"Stamping", "O8 4.2 2.2 M8 6.4 V9 M3.5 9 H12.5 V11.5 H3.5 Z M2.5 14 H13.5"},
    {"CellularNoise", "M8 7.5 V2 M8 7.5 L2.5 11 M8 7.5 L13.5 11 D4.5 5 1 D11.5 5 1 D8 12 1"},
    {"CoherentNoise", "T8 4.5 1 @wave T8 8 1 @wave T8 11.5 1 @wave"},
    {"GaborWaveFbm", "O8 8 6 M5.2 10.8 L10.8 5.2 M3.8 8 L8 3.8 M8 12.2 L12.2 8"},
    {"Gavoronoise", "M1.5 12.5 C3 5 6.5 5 8 12.5 C9.5 5 13 5 14.5 12.5 ~ D4.7 3.6 .9 D11.3 3.6 .9"},
    {"HemisphereFieldFbm", "M1.5 12.5 H14.5 U5 12.5 3.2 180 360 U11.2 12.5 2.3 180 360 ~ U8.6 6 1.6 180 360 M6.2 6 H11"},
    {"Phasor", "O8 8 6 M8 8 L12.2 3.8 D8 8 1.1 ~ M8 8 H14"},
    {"PolygonField", "M5.5 3 L9 5 V9 L5.5 11 L2 9 V5 Z M11.5 8.5 L14.5 13.5 H8.5 Z"},
    {"PolygonFieldFbm", "T5.8 6.6 .64 @hex T11.6 11 .34 @hex T12.6 4 .2 @hex"},
    {"WaveletNoise", "M1.5 9 C3 9 3.5 11.5 5 11.5 C6.5 11.5 6.5 3 8 3 C9.5 3 9.5 11.5 11 11.5 C12.5 11.5 13 9 14.5 9"},
    {"Band", "M1.5 5.5 H14.5 M1.5 10.5 H14.5 % M1.5 5.5 H14.5 V10.5 H1.5 Z"},
    {"Bump", "@hill"},
    {"Cone", "M8 2.5 L2.5 11.5 M8 2.5 L13.5 11.5 E8 11.5 5.5 2"},
    {"Constant", "~ @axes ! M2.5 7 H14"},
    {"GaussianPulse", "~ M1.5 13 H14.5 ! M2 13 C6.5 13 6.5 3 8 3 C9.5 3 9.5 13 14 13"},
    {"Paraboloid", "E8 4.5 5.5 2 M2.5 4.5 C2.5 10.5 5.5 13.5 8 13.5 C10.5 13.5 13.5 10.5 13.5 4.5"},
    {"PolarShape", "M8 8 C5 2 11 2 8 8 C14 5 14 11 8 8 C11 14 5 14 8 8 C2 11 2 5 8 8"},
    {"QuadSurface", "M2 6 C6 2.5 10 9.5 14 6 M2 11.5 C6 8 10 15 14 11.5 M2 6 V11.5 M14 6 V11.5"},
    {"Slope", "M2 13.5 L14 4.5 V13.5 Z"},
    {"Step", "M1.5 12 H8 V4 H14.5"},
    {"WaveDune", "M1.5 12 C4.5 11.5 6 6 7.5 5 L8.5 12 C11 11.5 12.5 6 14 5"},
    {"WaveSine", "M1.5 8 C3.5 2.5 6 2.5 8 8 C10 13.5 12.5 13.5 14.5 8"},
    {"WaveSquare", "M1.5 11.5 H4.5 V4.5 H8 V11.5 H11.5 V4.5 H14.5"},
    {"WaveTriangular", "M1.5 11.5 L4.75 4.5 L8 11.5 L11.25 4.5 L14.5 11.5"},
    {"Badlands", "M1.5 13.5 H3 V8 H6 V13.5 H8 V5 H11.5 V13.5 H14.5 ~ M8 8 H11.5 M3 10.5 H6"},
    {"BasaltField", "T5 5.4 .44 @hex T11 5.4 .44 @hex T8 10.7 .44 @hex"},
    {"Circus", "M2.5 12.5 V9 A8 9 5.5 180 360 V12.5 ~ M5.2 12.5 H10.8"},
    {"Crater", "M1.5 11 C3 11 3.5 8.5 4.8 8.5 C6 8.5 6 12.5 8 12.5 C10 12.5 10 8.5 11.2 8.5 C12.5 8.5 13 11 14.5 11"},
    {"CraterField", "O4.5 5 2.4 O11.6 4.4 1.7 O9.4 11 3 O3.6 12 1.4"},
    {"Island", "M3.5 10.5 C5 5.5 11 5.5 12.5 10.5 ~ M1.5 10.5 H14.5 M4 13.2 H12"},
    {"IslandChain", "M1.5 10.5 C2.5 7.5 5 7.5 6 10.5 M6.5 10.5 C7.3 6 9.7 6 10.5 10.5 M11 10.5 C11.6 8.5 13.6 8.5 14.5 10.5 ~ M2.5 13.2 H13.5"},
    {"IslandLandMask", "# M4 4 C7 2 12 3 13 6.5 C14 10 11 13.5 7.5 13 C4 12.5 1.5 9 4 4 Z"},
    {"MountainCone", "M1.5 13.5 C5 12.5 6.5 8 8 2.5 C9.5 8 11 12.5 14.5 13.5"},
    {"MountainInselberg", "M1.5 12.5 H4 C4.5 6 6 4.5 8 4.5 C10 4.5 11.5 6 12 12.5 H14.5"},
    {"MountainStump", "M1.5 13 L5 5.5 L7 6.5 L9 5 L11 6 L14.5 13"},
    {"MountainTibesti", "@mount ~ M8 3 L6 13 M8 3 L10 13"},
    {"Multisteps", "M1.5 13 H3.5 V9.5 H5.5 V6 H10.5 V9.5 H12.5 V13 H14.5"},
    {"Plates", "@box M7 2 L8.5 7.5 L14 9 M8.5 7.5 L5 14"},
    {"Rift", "M1.5 5 H6.5 L8 13.5 L9.5 5 H14.5"},
    {"ShatteredPeak", "M1.5 13 L6.5 4 L8 7 L9.5 3 L11 7.5 L14.5 13 ~ M8 7 L7 10 L8.5 13"},
    {"ValleyHead", "M3 14 V7 C3 3.5 13 3.5 13 7 V14 ~ M6 14 V8.5 C6 6.5 10 6.5 10 8.5 V14"},
    {"Volcano", "M1.5 13.5 C4.5 12.5 5.5 8.5 6.2 6.5 C7.2 7.5 8.8 7.5 9.8 6.5 C10.5 8.5 11.5 12.5 14.5 13.5 ~ M7.2 5 C6.5 3.8 7.5 3 8 2.2 C8.5 3 9.5 3.8 8.8 5"},
    {"KernelCupola", "@box M4.5 11 C4.5 5 11.5 5 11.5 11"},
    {"KernelDiskSmooth", "@box O8 8 3.2"},
    {"KernelGabor", "@box M5.5 5.5 V10.5 M8 4.5 V11.5 M10.5 5.5 V10.5"},
    {"KernelPrim", "@box D8 8 1.7"},
    {"White", "@box D5 5 .8 D9 4.5 .8 D11.5 7 .8 D6.5 8 .8 D4.5 11 .8 D8.5 11.5 .8 D11.5 10.8 .8"},
    {"WhiteDensityMap", "@box D4.5 8.6 .8 D4.6 11.4 .8 D6.6 10 .8 D7.2 12 .8 D8.6 8.2 .8 D11 5 .8 D9.8 11.2 .8"},
    {"WhiteSparse", "@box D5.5 5.5 .9 D10.5 7.5 .9 D6.5 11 .9"},

    // --- Rock
    {"CloudToRocks", "T9.6 9 .7 @rock T8 8 1 D2.5 3.8 1 D6.2 2.6 1 D2.4 8 1"},
    {"PlaceRocksProcedural", "T4.6 5 .42 @rocko T11 6.5 .5 @rocko T6.5 11.5 .5 @rocko"},
    {"RockSimulation", "T9 9.2 .7 @rock T8 8 1 ~ M2 2.5 L4.5 5 M5.5 1.5 L7 3 M1.5 6.5 L3 8"},
    {"RocksProcess", "T7 9.2 .76 @rock T12.6 3.6 .3 @spark"},
    {"RocksToHeightmap", "@box T8 8 .56 @rocko"},

    // --- Routing
    {"Thru", "M1.5 8 H14 K14 8 0 3 M6 2.5 V5.5 M6 10.5 V13.5"},
    {"Toggle", "R1.5 4.5 13 7 3.5 D10.5 8 2"},

    // --- Terrain Features
    {"Terrain Features/Advanced", "=Rugosity"},
    {"Terrain Features/Clustering", "=KmeansClustering2"},
    {"Terrain Features/Landform", "=ValleyWidth"},
    {"Terrain Features/Mask Operations", "=CombineMask"},
    {"Terrain Features/Morphology", "=MorphologicalOperators"},
    {"Terrain Features/Selector", "M2 5 V3.5 Q2 2 3.5 2 H5 M11 2 H12.5 Q14 2 14 3.5 V5 M14 11 V12.5 Q14 14 12.5 14 H11 M5 14 H3.5 Q2 14 2 12.5 V11 D8 8 1.7"},
    {"Curvatures", "M1.5 11 C5 3 11 3 14.5 11 ~ O8 9.6 3.6"},
    {"LocalMetrics", "M3.5 13.5 V9 M8 13.5 V4 M12.5 13.5 V7 ~ M1.5 13.5 H14.5"},
    {"MorphologicalOperators", "R2 5.5 8.5 8.5 1.5 O10.5 5.5 3.5"},
    {"Rugosity", "M1.5 10 L3 7.5 L4.5 10.5 L6 6.5 L7.5 10 L9 7 L10.5 10.5 L12 6.5 L13.5 9.5 L14.5 8 ~ M1.5 13 H14.5"},
    {"KmeansClustering2", "D4 5 1 D6.2 3.4 1 D3.5 8 1 D6.5 6.8 1 ~ D10 10 1 D12.5 9 1 D10.5 13 1 D13 12.5 1"},
    {"KmeansClustering3", "D3.5 4 1.1 D6.2 3 1.1 D5.4 6.2 1.1 ~ D11 5.5 1.1 D13.2 7.4 1.1 D10.8 8.4 1.1 ! O5 11 1.2 O8.2 12.6 1.2 O4.6 13.6 1.2"},
    {"SelectSoil", "T8 5 1 @wave T8 8 1 D4 9.5 .9 D8 9.5 .9 D12 9.5 .9 D6 12.8 .9 D10 12.8 .9"},
    {"ValleyWidth", "M1.5 4 L5.5 13 H10.5 L14.5 4 M4.6 7.5 H11.4 K4.6 7.5 180 2.4 K11.4 7.5 0 2.4"},
    {"CombineMask", "O6 8 4.2 O10 8 4.2 % M8 4.31 A6 8 4.2 -61.5 61.5 A10 8 4.2 118.5 241.5 Z"},
    {"ScanMask", "O8 8 5 M1.5 8 H14.5 ~ M4.6 5.5 H11.4 M4.6 10.5 H11.4"},
    {"AreaRemove", "O5.5 6 3.3 ~ O11.5 11.5 2.2 ! M9.8 9.8 L13.2 13.2 M13.2 9.8 L9.8 13.2"},
    {"DistanceShaper", "M2 12.5 H14 K2 12.5 180 2.6 K14 12.5 0 2.6 M2 8 C6 8 6 2.5 14 2.5"},
    {"DistanceTransform", "R2 2 12 12 3 ~ R4.4 4.4 7.2 7.2 2 ! D8 8 1.1"},
    {"MakeBinary", "@box # M8 2 H11.5 Q14 2 14 4.5 V11.5 Q14 14 11.5 14 H8 Z"},
    {"RelativeDistanceFromSkeleton", "M8 2.5 V7.5 L3.5 12.5 M8 7.5 L12.5 12.5 D12.6 4.6 1.1 ~ M12.6 4.6 H8.6"},
    {"Skeleton", "~ M8 1.5 C11 1.5 11 5 10.5 7 L14.5 12 C14.5 14 12 14.5 11 13 L8 10 L5 13 C4 14.5 1.5 14 1.5 12 L5.5 7 C5 5 5 1.5 8 1.5 Z ! M8 4 V7.5 L4 12 M8 7.5 L12 12"},
    {"SelectCurvature", "~ M1.5 12 C5 12 5.5 4 8 4 C10.5 4 11 12 14.5 12 ! M5.9 6.1 C6.6 4.6 7.2 4 8 4 C8.8 4 9.4 4.6 10.1 6.1"},
    {"SelectMultiband3", "R2 2.4 12 2.8 1.4 ~ R2 6.6 12 2.8 1.4 ! # R2 10.8 12 2.8 1.4"},
    {"SelectSlope", "~ M1.5 13 H4.5 M9.5 4 H14.5 ! M4.5 13 L9.5 4"},
    {"SelectTransitions", "~ @box ! M8 2 C6 5 10 7 8 9 C6.5 11 9 12.5 8 14"},
    {"SelectValue", "~ @mount % M3.9 9.3 L5.9 6.2 H10.1 L12.1 9.3 Z ! M3.9 9.3 H12.1 M5.9 6.2 H10.1"},

    // --- Texture
    {"ColorAdjust", "M2 4.5 H14 M2 8 H14 M2 11.5 H14 D5 4.5 1.6 D10.5 8 1.6 D7 11.5 1.6"},
    {"ColorizeBivariate", "@axes D6 10 .8 D10.2 10 1.2 D6 6 1.2 D10.6 5.4 1.8"},
    {"ColorizeGradient", "R2 5 12 6 2 % M6 5 H10 V11 H6 Z # M10 5 H12 Q14 5 14 7 V9 Q14 11 12 11 H10 Z"},
    {"ColorizeLIC", "M2 4.5 C5 2.5 11 6.5 14 4.5 M2 8 C5 6 11 10 14 8 M2 11.5 C5 9.5 11 13.5 14 11.5"},
    {"ColorizeSolid", "# R2.5 2.5 11 11 3"},
    {"MixNormalMap", "M2 13 H14 M6 13 L4.2 5 K4.2 5 -103 2.8 M10 13 L11.8 5 K11.8 5 -77 2.8"},
    {"MixTexture", "R2 2 8 8 1.8 R6 6 8 8 1.8 ~ M10 6 V14 M6 10 H14"},
    {"MixTextureMasked", "R2 2 8 8 1.8 R6 6 8 8 1.8 # M10 6 H12.2 Q14 6 14 7.8 V12.2 Q14 14 12.2 14 H10 Z"},
    {"SetAlpha", "# R2 2 8 8 1.8 ! % R6 6 8 8 1.8 ! R6 6 8 8 1.8"},
    {"TextureAdvectionParticle", "M2 5.5 C5 5.5 6 8.5 9 8.5 D10.6 8.5 1.1 M2 11 C4 11 5 13.2 7 13.2 D8.6 13.2 1.1 M7 3 C9 3 10 4.5 12 4.5 D13.5 4.5 1.1"},
    {"TextureSelectColor", "M8.6 4.4 L11.6 7.4 M10.1 5.9 L4.5 11.5 L4 13 L2.5 13.5 L3 12 L8.6 6.4 M11.2 4.8 L12.4 3.6 D12.7 3.3 1.6"},
    {"TextureSplitChannels", "D2.5 8 1.2 M2.5 8 H6 L9.5 3.5 H13.5 M6 8 H13.5 M6 8 L9.5 12.5 H13.5"},
    {"TextureToHeightmap", "@box M4 11.5 L6.5 6.5 L8.5 9.5 L10 7.5 L12 11.5"},
    {"TextureTransform", "~ R3.5 3.5 9 9 1.5 ! M10.5 13.4 L2.6 10.5 L5.5 2.6 L13.4 5.5 Z"},
    {"TextureUvChecker", "R2 2 12 12 1 # R2 2 4 4 0 R10 2 4 4 0 R6 6 4 4 0 R2 10 4 4 0 R10 10 4 4 0"},
    {"TerrainTexture", "M1.5 9.5 L6 3 L8.6 7 L10.4 4.8 L14.5 9.5 # R1.5 11.5 4.33 2.5 .6 R10.17 11.5 4.33 2.5 .6 ! R1.5 11.5 13 2.5 .6"},

    // --- WIP
    {"AeolianErosion", "M2 5.5 H9.5 C11.5 5.5 12.5 4.5 12.5 3.5 C12.5 2.3 11.5 2 10.8 2.6 M2 8.5 H12 C13.5 8.5 14.3 9.5 14 10.6 C13.7 11.6 12.6 11.8 12 11 M2 11.5 H7.5"},
    {"Caldera", "M1.5 13 L5.5 5 L8 8.5 L10.5 5 L14.5 13"},
    {"CoastalFetch", "M12 2 V14 M2 8 H9.4 K9.4 8 0 3 ~ M2 4 H6 M2 12 H6"},
    {"Dendry", "M8 14 V8 M8 11 L4.5 8 V5 M8 8 L11.5 5 V2.5 M8 8 L6 5.5 M11.5 5 L13.5 4 M4.5 8 L2.5 7"},
    {"ExportAsCubemap", "M5 3.5 H8 V6.5 H14 V9.5 H8 V12.5 H5 V9.5 H2 V6.5 H5 Z ~ M5 6.5 V9.5 M8 6.5 V9.5 M11 6.5 V9.5 M5 6.5 H8 M5 9.5 H8"},
    {"ExportScene", "@peaks O3.6 4.4 1.5 @out"},
    {"FlowFixingMST", "D3 4 1.2 D11 3 1.2 D7.5 8 1.2 D3.5 12.5 1.2 D13 11.5 1.2 M3 4 L7.5 8 L11 3 M7.5 8 L3.5 12.5 M7.5 8 L13 11.5"},
    {"FlowFixingPriorityFlood", "D3 4 1.2 D11 3 1.2 D7.5 8 1.2 D3.5 12.5 1.2 D13 11.5 1.2 M3 4 L7.5 8 L11 3 M7.5 8 L3.5 12.5 M7.5 8 L13 11.5"},
    {"FlowSimulationViscous", "M2 5 H7 C11 5 13.5 7 13.5 9.5 C13.5 12 11.5 13.5 9 13.5 H2 M4 9.3 H9.2 K9.2 9.3 0 2.6"},
    {"FlowStream", "M3 2 C1.5 6.5 9.5 6 8 10 C7.3 12 9 12.8 12.4 12.8 K12.4 12.8 0 2.6"},
    {"HydraulicBlur", "T6 8 .78 @drop T8 8 1 ~ M11.5 5 H14.5 M12 8 H14.5 M11.5 11 H14.5"},
    {"HydraulicMcDonald", "T5.5 6 .6 @drop T8 8 1 M1.5 13.5 C6 13.5 9 12 14.5 6 ~ M6 14.4 C9 14 12 12.5 14.5 10"},
    {"HydraulicProcedural", "T6.4 8.8 .78 @drop T12.4 3.8 .3 @spark"},
    {"HydraulicSchott", "T8 5 .52 @drop T8 8 1 M8 9.8 V11 L4 14.5 M8 11 L12 14.5"},
    {"HydraulicVpipes", "T8 5 .5 @drop T8 8 1 R1.5 10 4.2 4.2 1 R10.3 10 4.2 4.2 1 M5.7 12.1 H10.3"},
    {"Kuwahara", "@box M8 2 V14 M2 8 H14 % M2 4.5 Q2 2 4.5 2 H8 V8 H2 Z"},
    {"LevelSetCurvature", "M8 2 C10 2 10.5 4 12.5 4.5 C14.5 5 14.5 9 13 10 C11.5 11 12 14 9 14 C6 14 6.5 11.5 4 11 C1.5 10.5 1.5 6 3.5 5 C5.5 4 6 2 8 2 Z ~ O8 8 2.8"},
    {"MakePeriodicStitching", "@box ~ M8 2 V14 ! M6.5 4.2 L9.5 5.2 M6.5 7.2 L9.5 8.2 M6.5 10.2 L9.5 11.2"},
    {"MeanShift", "D8 8 1.5 D2.5 2.5 1 D13.5 2.5 1 D2.5 13.5 1 D13.5 13.5 1 M4 4 L5.8 5.8 M12 4 L10.2 5.8 M4 12 L5.8 10.2 M12 12 L10.2 10.2"},
    {"MountainRangeRadial", "M8 8 V2 M8 8 L13.5 5 M8 8 L13 12.5 M8 8 L4.5 13.5 M8 8 L2 6 D8 8 1.4"},
    {"Mudslide", "M1.5 5.5 L14.5 13.5 M4 3 L10.6 7.1 K10.6 7.1 32 2.8"},
    {"NormalMapToHeightmap", "@box M4.6 11 H11.4 M8 11 V5.4 K8 5.4 -90 2.8"},
    {"QuiltingBlend", "@quilt M2 8 L5 6.5 L8 9.5 L11 6.5 L14 8"},
    {"QuiltingExpand", "R2 5 9 9 2 M6.5 5 L5.5 8 L7.5 10.5 L6.5 14 @out"},
    {"QuiltingShuffle", "R2 2 5 5 1.2 R9 9 5 5 1.2 M9.5 3 H12.5 V6.4 K12.5 6.4 90 2.2 M6.5 13 H3.5 V9.6 K3.5 9.6 -90 2.2"},
    {"SedimentDeposition", "D4 3 .9 D9 2.5 .9 D12.5 5 .9 D6.5 6.5 .9 M1.5 10.5 C5 9 11 12 14.5 10.5 ~ M1.5 13.5 C5 12 11 15 14.5 13.5"},
    {"SnowSimulation", "@flake M6 3 L8 4.6 L10 3 M6 13 L8 11.4 L10 13"},
    {"TextureQuiltingExpand", "R2 5 9 9 2 M6.5 5 L5.5 8 L7.5 10.5 L6.5 14 % M2 7 Q2 5 4 5 H6.5 L5.5 8 L7.5 10.5 L6.5 14 H4 Q2 14 2 12 Z ! @out"},
    {"TextureQuiltingShuffle", "# R2 2 5 5 1.2 ! R9 9 5 5 1.2 M9.5 3 H12.5 V6.4 K12.5 6.4 90 2.2 M6.5 13 H3.5 V9.6 K3.5 9.6 -90 2.2"},
};

// clang-format on

const std::size_t node_icon_part_count = sizeof(node_icon_parts) /
                                         sizeof(node_icon_parts[0]);
const std::size_t node_icon_drawing_count = sizeof(node_icon_drawings) /
                                            sizeof(node_icon_drawings[0]);

} // namespace hesiod

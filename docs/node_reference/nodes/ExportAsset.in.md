## Streaming large GLB assets

For **triangles (optimized)** exported as **GLB2**, enable **Stream Optimized GLB
(No Mask)** to write geometry and PNG images incrementally. Use disk-backed graph
storage (`--min-memory` for batch runs) to avoid keeping the source terrain in RAM.

Streaming supports Flip-X, Flip-Y, Fit Boundaries, color textures and all detail
normal blending methods. It requires an unmasked heightmap with finite values in
`[-1,1]`; detail normals must have the same resolution as the heightmap. Other
formats and masked exports use the existing exporter with streaming disabled.

Max Error is checked at every source-grid sample against the serialized mesh, in
source-height units, with a `2e-6` arithmetic allowance. If float coordinates cannot
meet that bound, the export fails and preserves existing outputs. This checks
sampled heights, not every point of a continuous surface. A zero Elevation Scale
produces a flat mesh.

Shared tile edges use welded indices. The GLB contains positions and UVs, with
external PNG color and normal maps; it does not contain vertex normals or tangents.
The writer uses temporary disk space (geometry spools plus the assembled GLB and
a sparse border-index table). GLB files must fit its 32-bit size limit, below 4 GiB.
The mesh and images are staged together; ordinary publication errors are rolled
back. This does not guarantee recovery of an entire asset set after power loss.

# Streaming ExportAsset integration — 16 December 2026

The sequential GLB/PNG prototype is integrated into current Hesiod dev as the
opt-in **Stream Optimized GLB (No Mask)** setting on ExportAsset. It requires
GLB2, optimized triangles, no mask and finite heights in `[-1,1]`. Color, flips,
Fit Boundaries and all five detail-normal blending methods are supported; detail
normals must match the elevation resolution.

This implementation follows the local `prototype/599-tiled-meshing` experiment
at `4bd129e29`. The historical experiment and its measurements are preserved;
the measurements below are new **whole-Hesiod** runs, not pooled prototype data.

## Changes and correctness

- Mesh one tile at a time and spool geometry to disk. Weld shared-border vertices
  using a disk-backed index table, without retaining the mesh or an Assimp scene.
- Generate RGBA16 color/normal PNGs in fixed-height strips, including detail-normal
  blending. Image workspace grows with width, not image area. Source storage keeps
  its original policy; these measurements use disk-backed sources.
- Compute output coordinates in double before float serialization and round outer
  extents outward. This resolves the eight previously uncovered `fit=false`
  boundary cases without relaxing containment tolerance or extrapolating samples.
- Reserve half the requested error for triangulation, then check the **serialized
  coordinates** of each tile at every source-grid sample it covers. Reject
  uncovered samples or error above the requested epsilon plus `2e-6` in source
  height units. This is a sampled-height contract, not a continuous-surface bound.
  A zero elevation scale explicitly flattens the mesh.
- Stage mesh and sidecars before publication. Roll back ordinary publication
  errors, preserving earlier outputs; this is not a power-loss transaction.
- Keep the previous exporter available. The streaming setting defaults to off.
  The original rectangular optimized exporter (#600) was not changed here.

## Actual application memory

The same executable evaluates identical graphs and settings with streaming off
and on. Sources are GaussianPulse or seeded White plus ColorizeGradient. Each
run includes normal PNG generation, color PNG generation and GLB export. The
requested meshing error is `0.0005`, Fit Boundaries is true, source tile cores
are fixed at 256×256, overlap is zero, execution uses one OpenMP thread and
`--min-memory`. Mask/detail inputs are excluded from this measurement matrix;
detail blending is covered separately by correctness tests.

Peak RSS includes application startup, inputs, graph computation, exporter and
teardown. It excludes GPU memory and filesystem page cache. It is not an
allocation-ownership measurement. The two exporters can choose different
triangulations; equality of GLB bytes is neither expected nor claimed. Only the
new path enforces the final serialized-height bound at runtime.

| Terrain | Resolution | Existing peak RSS (MiB) | Streaming peak RSS (MiB) | Reduction | Repetitions per mode |
|---|---:|---:|---:|---:|---:|
| Hill | 512² | 356.67 | 341.58 | 4.23% | 3 |
| Hill | 1024² | 407.49 | 341.12 | 16.29% | 3 |
| Hill | 2048² | 627.36 | 342.63 | 45.39% | 3 |
| Noise | 512² | 485.38 | 342.77 | 29.38% | 3 |
| Noise | 1024² | 919.38 | 342.79 | 62.71% | 3 |
| Noise | 2048² | 2,848.19 | 342.85 | 87.96% | 3 |
| Hill | 4096² | 1,429.88 | 347.39 | 75.70% | 1 |
| Noise | 4096² | 10,189.42 | 346.06 | 96.60% | 1 |

The first six rows are medians of three fresh processes per mode, with mode order
alternated between repetitions. The last two are separate single-observation
checks, not confidence estimates. All **40 measured application runs** completed
and passed graph/log/output checks. A separate four-run smoke is excluded from
these statistics, including its larger first-process startup peak.

All 20 streaming runs verified every source-grid sample. The largest recorded
height error was **0.000312646912** in 4096² noise, below the `0.000502` acceptance
threshold. Both 4096² streaming runs checked 16,777,216 samples. See
[evidence/summary.json](evidence/summary.json) for ranges and per-cell errors,
and `primary-runs.json` / `4096-runs.json` for individual observations.

## Validation

- Full current-dev application build and link succeeded: Linux x86-64, GCC 16.2,
  Qt 6.12, Assimp 6.0.5, OpenCV 4.13, RelWithDebInfo, Tracy off, USD enabled.
- **54/54** native regression cases passed: serialized-surface reconstruction,
  welded index topology, rectangular/minimal dimensions, flips, both boundary
  policies, disk storage/halos, pixel comparisons for every detail blending mode,
  source-pin cleanup and failure rollback.
- The same suite passed with **ASan/UBSan and leak detection**. Instrumentation
  covers the new writer, image processing, bundle publication, mesher derivative
  and tests. Existing dependency libraries are not instrumented. Leak detection
  required execution outside the sandbox's tracing restrictions.
- **20/20 paired image comparisons** passed across the application matrix, checking
  every decoded channel of both PNGs. Color pixels are exact; normal pixels differ
  by at most one 16-bit level (`1/65535`), consistent with strict versus fast-math
  normal arithmetic. Compressed PNG bytes are not expected to match.
- Khronos glTF validator `2.0.0-dev.3.10`: **8/8 representative streaming GLBs**
  (both terrains at all four sizes), **zero errors**. Each has one warning about
  renderer-generated tangent space; the writer emits positions/UVs, not vertex
  normals or tangents. External PNG references resolve correctly.
- The dispatch profiling regression and all 14 focused memory-harness tests pass.
- Broader profiling-suite discovery hits the existing `ColorizeLIC.ports` list
  versus dictionary mismatch. The unchanged dev catalogue reproduces it. This
  unrelated harness defect is not repaired or counted as a passing suite here.

The existing exporter emits `exports/...` image URIs into a GLB already inside
`exports/` for these relative-filename fixtures. Khronos therefore reports two
missing-sidecar IO errors for each existing-path smoke GLB. This preexisting path
problem is recorded separately in `gltf-existing-path-limit.json`; pixel
comparisons read the actual sidecar files directly. The streaming bundle uses
correct relative URIs. No baseline asset-validity claim is made beyond the
recorded graph/file and image checks.

## Reproduction and evidence

Build with `HESIOD_ENABLE_TESTS=ON` and `HIGHMAP_ENABLE_STREAM_TESTS=ON`, then:

```sh
cmake --build build --target hesiod test_stream_asset compare_export_images
ctest --test-dir build -R '^(stream_asset|profiling_highmap)$' --output-on-failure
python3 scripts/profiling/stream_asset_study.py --binary build/bin/hesiod \
  --output /tmp/stream-memory-new --sizes 512 1024 2048 --repeats 3
python3 scripts/profiling/stream_asset_study.py --binary build/bin/hesiod \
  --output /tmp/stream-memory-4096-new --sizes 4096 --repeats 1
build/bin/compare_export_images BASELINE_EXPORT_DIRECTORY STREAM_EXPORT_DIRECTORY REPORT.json
```

On this Nix host the application requires
`OCL_ICD_VENDORS=/run/opengl-driver/etc/OpenCL/vendors` and access to the host
OpenCL driver, even though these graph algorithms run on CPU. Initial sandboxed
smokes failed before graph execution and are excluded. The standalone dependency
configuration initially disabled USD; current Hesiod needs it to link ExportScene,
so the final full build enables it.

The local HighMap implementation is committed as `aeee16ac4` on
`fix/599-streaming-glb`.

Measured bases are Hesiod `4a5b41a6` and HighMap
`aa7fe81d0459d26fb895223c804b5984759bf828`, plus the implementation fingerprinted
in `evidence/implementation-sha256.json`. The application binary hash and runtime
configuration are in each provenance file. Raw command requests, input fixtures,
application logs, measurements and completed-node logs are archived per run.
Large GLB/PNG artifacts remain locally under `/tmp/599-memory-primary` and
`/tmp/599-memory-4096`; their sizes and SHA-256 hashes are in the run records.

GLB's 32-bit length limit is enforced. Disk space includes geometry spools, the
assembled output and the border-index file; written pages can occupy OS cache
outside process RSS. Windows/macOS builds, masked exports, other file formats and
a whole-application sanitizer run are not established by these results. The
Assimp allocation issue for the existing exporter and the separate quilting
coverage issue remain outside this change.

# Export memory and quilting follow-ups — 17 December 2026

This implements HighMap #586 (Assimp export memory) and #593 (quilting crop
coverage). Measurements were captured on 17 December; final integration checks
were completed on 18 December 2026.
The original assessment and streaming-export studies remain separate.

## Implementation

HighMap builds pinned Assimp 6.0.5 with a local BSD-licensed patch. Its new
`Exporter::ExportInPlace` API runs the same required preprocessing directly on a
disposable caller-owned scene. The existing const exporter still copies and
preserves its input. Bundled Assimp explicitly disables inherited fast-math
flags, which otherwise break its GLB JSON writer. HighMap owns its scene with `std::unique_ptr`, including on
export failure. No private ABI or format-worker bypass is used.

Assimp vertex joining keeps indices into unchanged source buffers in its hash
table, instead of duplicating a `Vertex` with every possible UV/color channel.
Hashing, equality and index traversal remain unchanged; the lookup is destroyed
before vertex buffers are replaced. Joining remains enabled for formats that
require it. The patch has not been submitted or accepted upstream.

Empty masks and selections without triangles now return `false` before export.
The baseline could double-free zero-length buffers or crash in glTF2 for these
inputs. Existing usable triangle selections retain their output.

Quilting now adds a tile only when the old tile count plus the actual clamped
overlap does not cover the requested crop. This fixes non-divisible Shuffle,
Blend and resized Expand outputs while preserving already-valid seeded output.
The source-overlap calculation is shared with the core implementation, including
Blend sources of different sizes. The keep-input-shape Expand path is unchanged.

## Measurement scope

The exporter probe constructs a Gaussian height array and either an unmasked
regular triangle mesh or the original assessment's nonzero Gaussian mask. Both
use the same size, elevation scale, fit-boundaries policy, GLB2 format and color/
normal texture references. It does not generate PNGs or execute a Hesiod graph.
Peak RSS includes probe startup, source arrays and export, excludes filesystem
page cache/GPU memory, and is measured with fresh-child `wait4` accounting.

The baseline and candidate use locally built stock/patched Assimp at the same
v6.0.5 commit, GCC 16.2, RelWithDebInfo, and matching build flags. Probe and export
translation units use strict floating-point compilation in both builds. Other
linked HighMap code uses the application's normal release configuration.

Memory runs were frozen before adding the empty/point-only rejection guards;
all measured selections contain triangles, so those guards do not change the
measured algorithm or buffers. Binary/library fingerprints are recorded. Final
code receives separate format, sanitizer and integration validation. These
measurements are not pooled with whole-Hesiod measurements from earlier reports.

Median native peak RSS, three fresh processes per cell (36 successful runs):

| Grid | Selection | Stock MiB | Patched MiB | Reduction |
|---|---|---:|---:|---:|
| 512² | unmasked | 200.89 | 109.70 | 45.4% |
| 512² | gaussian | 201.11 | 117.38 | 41.6% |
| 1024² | unmasked | 638.36 | 271.86 | 57.4% |
| 1024² | gaussian | 638.12 | 291.07 | 54.4% |
| 2048² | unmasked | 2388.75 | 871.14 | 63.5% |
| 2048² | gaussian | 2388.42 | 997.83 | 58.2% |

Separate heaptrack captures, one per configuration (12 successful runs), show
the same heap totals for unmasked and Gaussian-mask export at the global peak:

| Grid | Stock live MiB | Patched live MiB | Stock scene-copy MiB | Patched scene-copy MiB | Stock join MiB | Patched join MiB |
|---|---:|---:|---:|---:|---:|---:|
| 512² | 123.99 | 44.29 | 19.95 | 0.00 | 81.71 | 6.00 |
| 1024² | 495.33 | 176.19 | 79.90 | 0.00 | 327.17 | 24.00 |
| 2048² | 1981.98 | 703.99 | 319.79 | 0.00 | 1310.03 | 96.00 |

Categories are disjoint stack attribution at each run’s single global peak.
The peak moves after the change; these are not sums of independent high-water
marks. Remaining join-attributed bytes include final mesh buffers, not just
temporary lookup storage. Heaptrack totals and native RSS measure different
things. No runtime-speed claim is made: other builds ran concurrently.

## Validation

- Assimp: all 587 upstream unit tests pass natively and with ASan/UBSan plus
  leak detection, including the new ownership and vertex-channel regressions.
- Export compatibility: 266/266 cases pass across 19 formats, seven input modes
  and both boundary policies, using valid PNG fixtures. The 190 triangle-bearing
  cases compare exact asset bytes or imported geometry/material snapshots; the
  76 empty/isolated-point cases verify clean rejection with no output. Only
  ASSXML/STEP creation timestamps are normalized. Byte comparisons avoid a
  legacy GLB1 importer inconsistency on odd index counts.
- Export sanitizer matrix: 266/266 pass with the export/probe translation units
  and all of Assimp instrumented. Other HighMap dependencies are not instrumented.
- HighMap export and rectangular geometry regressions: 6/6 and 12/12 pass against
  bundled static Assimp with its final floating-point flags.
- Quilting: the new coverage tests fail 33/42 on the baseline and pass 42/42
  after the fix; all 14 existing quilting tests pass. The changed quilting
  translation unit and tests also pass 42/42 under ASan/UBSan and leak detection.
  Combined export/quilting source passes the same 42 coverage cases.

The complete application builds on current dev. Both focused CTest suites
(`stream_asset`, `profiling_highmap`) pass, followed by four fresh application
exports (hill/noise, existing/streaming, 512²). These smoke runs validate the
integrated paths and are not added to the matched RSS study above.

Rechecking all 266 saved final bundled-library cases with the metadata-aware
comparison passes 266/266 cases (see `integrated-comparison-summary.json` in
the evidence archive). The Git-built
baseline identifies its Assimp revision in ASSXML/GLB1 metadata; the source-tarball
build identifies itself as revision zero. The comparison normalizes only that
build metadata, creation timestamps and the resulting GLB1 JSON alignment; all
other JSON fields and every byte of the binary payload remain compared. The
legacy writer’s header length omits JSON padding; the comparison accepts this
existing convention without changing the exported format.

The final sources are based on Hesiod `bd6af873` and HighMap `8b82cbe4a`.
The Nix Assimp fetch hash was evaluated and the offline source override/configure
path checked; a complete Nix package build was not run. Validation found and fixed
both the inherited fast-math flags and Git's silent patch-path skipping when a
fetched archive lives inside a parent repository. Final test logs refer to the
corrected builds, not the intermediate failures.

## Reproduction

HighMap's normal build enables `HIGHMAP_USE_PATCHED_ASSIMP`. Set it to `OFF` to
use stock system Assimp (the memory savings do not apply). For offline builds,
supply a writable pristine source copy through
`FETCHCONTENT_SOURCE_DIR_HIGHMAP_ASSIMP`. The exact source archive, checksum,
patch and ownership contract are documented in
[the HighMap patch README](https://github.com/ottolink-dev/HighMap/blob/770fb044aeaed0f8e7b12be636b095b22679f427/external/patches/README.md). Hesiod's Nix recipe supplies the
pinned source and the Git tool needed to apply the checked patch offline.

Build with `HIGHMAP_ENABLE_EXPORT_MEMORY_TESTS=ON` for `export_memory_probe`.
The adjacent `compare.py` compares baseline/candidate exports across the 266
cases; `measure.py` records native RSS or separate heaptrack runs. Use distinct
output directories for each run. Examples from the HighMap source root:

```sh
python3 tests/export_memory/compare.py \
  --baseline /path/to/baseline-probe --candidate /path/to/candidate-probe \
  --baseline-libs /path/to/stock-assimp/lib --candidate-libs /path/to/patched-assimp/lib \
  --output /tmp/export-comparison
python3 tests/export_memory/measure.py \
  --baseline /path/to/baseline-probe --candidate /path/to/candidate-probe \
  --baseline-libs /path/to/stock-assimp/lib --candidate-libs /path/to/patched-assimp/lib \
  --output /tmp/export-rss --sizes 512 1024 2048 --repeats 3
```

Add `--heaptrack /path/to/heaptrack --repeats 1` in a separate output directory
for allocation captures. Do not use instrumented RSS as native RSS. Export
collapsed stacks with `heaptrack_print --merge-backtraces=0
--flamegraph-cost-type=peak --print-flamegraph peak.txt` and sum disjoint stack
costs at that single global peak.

The [evidence directory](evidence/README.md) contains a compact result summary
and a compressed archive of the completed-run metadata, global-peak stack
exports, compatibility summaries, validation logs and fingerprints. Large
serialized assets and raw heaptrack captures remain under `/tmp/586-memory`,
`/tmp/586-heap` and `/tmp/586-compatibility-verified`; hashes identify them.
Linux is validated here; Windows/macOS builds were not run. The Assimp patch
remains a locally maintained dependency patch pending upstream review.

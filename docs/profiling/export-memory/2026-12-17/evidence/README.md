# Validation evidence

The [report](../README.md) explains measurement scope and limitations.
[summary.json](summary.json) contains the compact results;
[source-provenance.json](source-provenance.json) identifies the evaluated sources.

[validation-artifacts.tar.gz](validation-artifacts.tar.gz) preserves all original
per-case JSON results, test/build logs, allocation stack exports, fingerprints
and local analysis scripts. These generated artifacts are compressed to keep
the PR diff readable. No validation evidence was discarded.

Verify and extract locally:

```sh
sha256sum --check SHA256SUMS
mkdir validation-artifacts
tar -xzf validation-artifacts.tar.gz -C validation-artifacts
```

The archive contains `rss-runs.json`, `heap-peak-results.json`,
`integrated-comparison-summary.json` and the detailed test results referenced
by the report. Local build helper scripts are workspace snapshots for reference;
use the report's versioned CMake workflow for new builds.

# Native autotuner — GitHub Actions benchmark

[Workflow run 51685108371](https://github.com/vorobalek/tmp-playground/actions/runs/51685108371), scanner commit `962c0bba312418e341d3a84bf033b1e939577fa2`.

Four workers, synthetic registries, separate 128 MiB holdout corpus, three scan measurements per regime; throughput is median scan-only MiB/s. Registry preparation, input loading and tuning are excluded from throughput. All profiles returned 110 hits; 1,488 correctness configurations and dedicated tuner tests passed, including sanitized tests. Different secret counts ran on different virtual CPUs; compare profiles within each job, not absolute performance between jobs. Calibration timing is measured separately. No production secrets were used.

## 10,000 secrets — AMD EPYC 9V74 80-Core Processor

Calibration: 0.44 s, 13 geometry trials, selected 8 cursors per worker. The synthetic calibration throughput is not the independent holdout throughput.

| Profile | Median MiB/s | Min–max MiB/s | Index MiB | Hot shift table MiB | Anchor | q | Bits | Probes | Cursors | Confirmation slots | Shift slots |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| baseline | 2953.11 | 2802.15–2958.87 | 0.66 | 0.13 | 16 | 4 | 2 | 1 | 1 | 32768 | 524288 |
| prior-profile | 4765.80 | 4754.45–4774.25 | 0.66 | 0.13 | 16 | 4 | 2 | 1 | 8 | 32768 | 524288 |
| cursor-auto | 4756.70 | 4657.25–4760.03 | 0.66 | 0.13 | 16 | 4 | 2 | 1 | 8 | 32768 | 524288 |
| full-auto | 7562.67 | 7560.76–7585.23 | 0.79 | 0.25 | 24 | 4 | 2 | 1 | 8 | 32768 | 1048576 |

## 100,000 secrets — AMD EPYC 7763 64-Core Processor

Calibration: 1.599 s, 13 geometry trials, selected 32 cursors per worker. The synthetic calibration throughput is not the independent holdout throughput.

| Profile | Median MiB/s | Min–max MiB/s | Index MiB | Hot shift table MiB | Anchor | q | Bits | Probes | Cursors | Confirmation slots | Shift slots |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| baseline | 1551.19 | 1516.97–1551.61 | 6.39 | 1.00 | 16 | 4 | 2 | 1 | 1 | 262144 | 4194304 |
| prior-profile | 1854.81 | 1829.16–1865.43 | 6.39 | 1.00 | 16 | 4 | 2 | 1 | 4 | 262144 | 4194304 |
| cursor-auto | 1913.48 | 1805.18–1917.11 | 6.39 | 1.00 | 16 | 4 | 2 | 1 | 8 | 262144 | 4194304 |
| full-auto | 2348.17 | 2340.49–2354.59 | 9.39 | 4.00 | 24 | 4 | 4 | 1 | 32 | 262144 | 8388608 |

## 1,000,000 secrets — AMD EPYC 9V45 96-Core Processor

Calibration: 8.031 s, 14 geometry trials, selected 16 cursors per worker. The synthetic calibration throughput is not the independent holdout throughput.

| Profile | Median MiB/s | Min–max MiB/s | Index MiB | Hot shift table MiB | Anchor | q | Bits | Probes | Cursors | Confirmation slots | Shift slots |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| baseline | 1078.94 | 1077.98–1086.02 | 62.16 | 8.00 | 16 | 4 | 2 | 1 | 1 | 4194304 | 33554432 |
| prior-profile | 1371.56 | 1348.90–1398.67 | 62.16 | 8.00 | 16 | 4 | 2 | 1 | 16 | 4194304 | 33554432 |
| cursor-auto | 1458.47 | 1395.25–1464.61 | 62.16 | 8.00 | 16 | 4 | 2 | 1 | 16 | 4194304 | 33554432 |
| full-auto | 1763.79 | 1740.36–1803.30 | 62.91 | 8.00 | 16 | 5 | 2 | 1 | 16 | 8388608 | 33554432 |

## Reuse and security

The synthetic tuner returns CLI options and registry geometry; rebuild the fingerprint registry using the trusted producer when geometry changes. A fingerprint-only registry cannot reconstruct a different anchor. Cursor-only auto tuning works with the existing index. Profiles are not persisted automatically. Synthetic tuning optimizes the measured workload and machine, not an exhaustive or universal optimum; the exact matching guarantees do not depend on calibration. See the workflow artifacts for full trial data.

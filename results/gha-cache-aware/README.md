# GitHub Actions cache-aware scanner benchmark

[Run 51679996827](https://github.com/vorobalek/tmp-playground/actions/runs/51679996827), [engine revision d18fe2e](https://github.com/vorobalek/tmp-playground/tree/d18fe2e8ac1a5720d65590c7cc4089ccb51386f7). All three jobs passed, including 192 ASan/UBSan correctness configurations. Synthetic 128 MiB corpus, one warmup and three timed scans; median throughput. Index logical bytes, not peak RSS. Compare algorithms within each job, not across CPU models. Corpus, catalog, and runner topology are synthetic or guest-visible respectively.

## 10,000 secrets

AMD EPYC 9V74 80-Core Processor; 2 physical cores / 4 logical CPUs; L2 2 MiB (2 instances); L3 32 MiB (1 instance).

| Profile | 1 worker MiB/s | 2 physical cores MiB/s | 4 logical CPUs MiB/s | Index MiB | Primary hot KiB |
|---|---:|---:|---:|---:|---:|
| wm-q4 | 802.18 | 1727.44 | 3135.57 | 1.121 | 512.0 |
| wm-auto | 767.93 | 1547.62 | 2881.21 | 1.121 | 512.0 |
| wm-bitmap | 785.07 | 1566.30 | 2646.94 | 1.040 | 512.0 |
| wm-q6 | 715.08 | 1435.16 | 2604.47 | 1.121 | 512.0 |
| rkf-auto | 295.12 | 590.74 | 701.38 | 0.652 | 32.0 |
| rk-auto | 268.90 | 544.33 | 690.90 | 0.996 | 512.0 |
| rk-bitmap | 275.46 | 548.51 | 689.25 | 0.558 | 16.0 |
| rkf-bitmap | 295.59 | 586.12 | 648.84 | 0.571 | 32.0 |
| rkf-2 | 265.09 | 529.72 | 564.48 | 0.652 | 32.0 |
| ac-dense | 119.39 | 246.15 | 457.43 | 76.504 | — |
| ac-compact | 146.84 | 299.25 | 448.97 | 5.883 | — |
| rk-compact | 112.45 | 224.11 | 362.15 | 0.621 | 128.0 |

## 100,000 secrets

AMD EPYC 9V45 96-Core Processor; 2 physical cores / 4 logical CPUs; L2 2 MiB (2 instances); L3 32 MiB (1 instance).

| Profile | 1 worker MiB/s | 2 physical cores MiB/s | 4 logical CPUs MiB/s | Index MiB | Primary hot KiB |
|---|---:|---:|---:|---:|---:|
| wm-q4 | 622.21 | 1240.52 | 2437.49 | 9.959 | 4096.0 |
| wm-auto | 589.94 | 1171.33 | 2292.88 | 9.959 | 4096.0 |
| wm-bitmap | 585.62 | 1170.90 | 2174.25 | 9.387 | 4096.0 |
| wm-q6 | 539.05 | 1079.07 | 2062.47 | 9.959 | 4096.0 |
| rkf-auto | 344.45 | 684.54 | 857.65 | 6.209 | 256.0 |
| rk-bitmap | 310.96 | 630.65 | 825.45 | 5.528 | 128.0 |
| rkf-2 | 372.86 | 741.63 | 816.46 | 6.209 | 256.0 |
| rkf-bitmap | 339.79 | 672.02 | 808.51 | 5.637 | 256.0 |
| rk-auto | 189.95 | 380.80 | 555.42 | 6.959 | 2048.0 |
| ac-compact | 121.50 | 242.42 | 401.02 | 57.752 | — |
| rk-compact | 99.31 | 198.02 | 337.67 | 5.959 | 1024.0 |
| ac-dense | 84.00 | 188.87 | 325.01 | 752.789 | — |

## 1,000,000 secrets

AMD EPYC 7763 64-Core Processor; 2 physical cores / 4 logical CPUs; L2 1 MiB (2 instances); L3 32 MiB (1 instance).

| Profile | 1 worker MiB/s | 2 physical cores MiB/s | 4 logical CPUs MiB/s | Index MiB | Primary hot KiB |
|---|---:|---:|---:|---:|---:|
| wm-bitmap | 188.52 | 403.06 | 878.99 | 70.156 | 16384.0 |
| wm-auto | 132.23 | 413.53 | 805.72 | 81.591 | 16384.0 |
| rkf-bitmap | 133.68 | 271.82 | 321.20 | 56.156 | 2048.0 |
| rk-bitmap | 112.57 | 229.70 | 292.38 | 54.906 | 1024.0 |
| rkf-auto | 113.30 | 220.53 | 264.81 | 67.591 | 2048.0 |
| rk-auto | 68.06 | 194.57 | 248.99 | 65.591 | 16384.0 |
| rk-compact | 85.30 | 167.57 | 190.93 | 65.591 | 16384.0 |
| ac-compact | 48.94 | 103.97 | 166.69 | 565.183 | — |

Full per-configuration summaries are in `summary.json`. Original raw per-repeat JSON files are in the workflow artifacts. Hardware cache residency was not measured with performance counters. Only the synthetic corpus was scanned; production file traversal and secret-vault integration are outside this test.

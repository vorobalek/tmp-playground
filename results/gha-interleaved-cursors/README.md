# Interleaved Wu–Manber cursors benchmark

[Actions run 51683203921](https://github.com/vorobalek/tmp-playground/actions/runs/51683203921), [engine revision b00ff9d](https://github.com/vorobalek/tmp-playground/tree/b00ff9d9e1aa7c0e63c83f0235e79e2c0f272475). All three jobs succeeded, and 1488 correctness configurations passed with ASan/UBSan. Each job uses one 128 MiB synthetic input, fixed registries by profile, shuffled order, one warmup and three timed scans per configuration. Results are medians. Index bytes are logical bytes (cursor state is bounded stack memory). Scan timings exclude input read and registry/index construction; diagnostics replay the exact partitions after timing. Compare within a job: CPU models and VM conditions differ; no hardware performance counters are collected. RSS is not a reliable comparison of index layouts (identical per job due to inherited peak/launcher memory).

## 10,000 secrets

AMD EPYC 9V74 80-Core Processor, 2 MiB (2 instances) L2, 32 MiB (1 instance) L3.

| Profile | Workers | 1 cursor | 2 cursors | 4 cursors | 8 cursors | 16 cursors | Best speedup | Hot table MiB |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| wm8 | 1 | 862.41 | 1112.58 | 1739.23 | **1851.03** | 1609.22 | 2.15x | 0.500 |
| wm8 | 2 | 1652.85 | 2245.06 | 3526.87 | **3720.22** | 3106.63 | 2.25x | 0.500 |
| wm8 | 4 | 3122.76 | 3736.44 | **4861.78** | 4311.58 | 3948.84 | 1.56x | 0.500 |
| wm2 | 1 | 807.91 | 1072.97 | 1732.71 | 2060.98 | **2142.57** | 2.65x | 0.125 |
| wm2 | 2 | 1611.20 | 2139.75 | 3497.48 | 4110.98 | **4165.14** | 2.59x | 0.125 |
| wm2 | 4 | 2886.84 | 1584.52 | 4450.87 | **4780.71** | 4688.50 | 1.66x | 0.125 |
| wm-bloom | 1 | **950.84** | 775.48 | 858.59 | 845.66 | 798.71 | 1.00x | 0.063 |
| wm-bloom | 2 | **1893.85** | 1558.76 | 1707.24 | 1619.02 | 1526.34 | 1.00x | 0.063 |
| wm-bloom | 4 | **2811.11** | 2240.08 | 2413.24 | 2404.78 | 2054.90 | 1.00x | 0.063 |

## 100,000 secrets

AMD EPYC 9V74 80-Core Processor, 2 MiB (2 instances) L2, 32 MiB (1 instance) L3.

| Profile | Workers | 1 cursor | 2 cursors | 4 cursors | 8 cursors | 16 cursors | Best speedup | Hot table MiB |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| wm8 | 1 | 454.06 | 695.90 | **1008.83** | 768.94 | 756.69 | 2.22x | 4.000 |
| wm8 | 2 | 929.13 | 1428.50 | **2126.23** | 1602.97 | 1530.49 | 2.29x | 4.000 |
| wm8 | 4 | 1801.44 | **2495.62** | 2058.91 | 2199.23 | 2242.79 | 1.39x | 4.000 |
| wm2 | 1 | 525.55 | 747.29 | **1166.76** | 765.34 | 749.92 | 2.22x | 1.000 |
| wm2 | 2 | 1023.35 | 1512.37 | **2364.08** | 1525.31 | 1480.31 | 2.31x | 1.000 |
| wm2 | 4 | 2016.65 | 1310.76 | **2986.40** | 2123.88 | 2021.41 | 1.48x | 1.000 |
| wm-bloom | 1 | **612.58** | 525.50 | 561.34 | 497.39 | 399.35 | 1.00x | 0.500 |
| wm-bloom | 2 | **1223.10** | 1054.28 | 1116.75 | 1025.37 | 799.53 | 1.00x | 0.500 |
| wm-bloom | 4 | **1915.09** | 1636.89 | 1678.09 | 1565.83 | 1260.39 | 1.00x | 0.500 |

## 1,000,000 secrets

INTEL(R) XEON(R) PLATINUM 8573C, 4 MiB (2 instances) L2, 260 MiB (1 instance) L3.

| Profile | Workers | 1 cursor | 2 cursors | 4 cursors | 8 cursors | 16 cursors | Best speedup | Hot table MiB |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| wm8 | 1 | 110.87 | 234.46 | 393.78 | 477.78 | **551.68** | 4.98x | 32.000 |
| wm8 | 2 | 229.35 | 489.61 | 795.84 | 953.24 | **1048.23** | 4.57x | 32.000 |
| wm8 | 4 | 440.59 | 830.67 | 1132.26 | 1343.24 | **1374.33** | 3.12x | 32.000 |
| wm2 | 1 | 169.39 | 249.54 | 370.09 | 447.13 | **497.71** | 2.94x | 8.000 |
| wm2 | 2 | 339.33 | 492.43 | 733.49 | 902.58 | **1023.19** | 3.02x | 8.000 |
| wm2 | 4 | 586.86 | 807.65 | 1042.78 | 1195.16 | **1292.63** | 2.20x | 8.000 |
| wm-bloom | 1 | 189.91 | 190.49 | 207.50 | **208.61** | 203.95 | 1.10x | 4.000 |
| wm-bloom | 2 | 375.16 | 378.18 | **413.84** | 356.80 | 399.36 | 1.10x | 4.000 |
| wm-bloom | 4 | 532.64 | 516.43 | 570.51 | **572.97** | 547.62 | 1.08x | 4.000 |

One-cursor execution remains the default; tune explicitly with `--cursors-per-thread N`. `summary.json` stores every configuration's diagnostics, build time and scan summary. Raw repetitions are in the workflow artifacts.

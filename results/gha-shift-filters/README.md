# Packed shift filter benchmark

[Actions run 51681931058](https://github.com/vorobalek/tmp-playground/actions/runs/51681931058), [engine revision 9d023ad](https://github.com/vorobalek/tmp-playground/tree/9d023ad6f5efcc5e652cb47023bd916b3ee51054). All three jobs passed; 400 correctness configurations passed under ASan/UBSan. Synthetic 128 MiB corpus; three timed scans and one warmup, median throughput. All profiles share a 16-byte anchor, q=4, and bitmap confirmation index; slot count is auto-sized by byte budget. `wm4-small` uses a tighter L3 budget. The shift diagnostic is untimed. RSS values are identical within each job and may include inherited pre-exec peak memory, so do not use them to rank layouts. Compare within each size job; machines differ. Actual cache misses were not measured.

## 10,000 secrets

AMD EPYC 7763 64-Core Processor, 1 MiB (2 instances) L2, 32 MiB (1 instance) L3.

| Profile | 1 worker MiB/s | 4 workers MiB/s | Shift MiB | Full index MiB | Mean shift | Zero shift % |
|---|---:|---:|---:|---:|---:|---:|
| wm2 | 719.45 | 2564.25 | 0.125 | 0.665 | 10.903 | 1.92 |
| wm-bloom | 846.83 | 2479.83 | 0.063 | 0.602 | 10.327 | 22.27 |
| wm4-small | 681.91 | 2442.11 | 0.250 | 0.790 | 11.400 | 1.92 |
| wm8 | 633.59 | 2390.65 | 0.500 | 1.040 | 11.400 | 1.92 |
| wm4 | 710.20 | 2369.14 | 0.250 | 0.790 | 11.400 | 1.92 |
| wm2-2 | 549.84 | 2007.04 | 0.125 | 0.665 | 11.727 | 0.17 |
| wm-bloom-2 | 614.23 | 1899.36 | 0.063 | 0.602 | 11.135 | 15.54 |

## 100,000 secrets

AMD EPYC 9V45 96-Core Processor, 2 MiB (2 instances) L2, 32 MiB (1 instance) L3.

| Profile | 1 worker MiB/s | 4 workers MiB/s | Shift MiB | Full index MiB | Mean shift | Zero shift % |
|---|---:|---:|---:|---:|---:|---:|
| wm2 | 687.23 | 2616.88 | 1.000 | 6.387 | 10.229 | 2.70 |
| wm-bloom | 782.18 | 2333.10 | 0.500 | 5.887 | 9.510 | 29.08 |
| wm8 | 572.08 | 2204.38 | 4.000 | 9.387 | 10.869 | 2.70 |
| wm4 | 585.74 | 2204.30 | 2.000 | 7.387 | 10.869 | 2.70 |
| wm4-small | 579.94 | 2200.12 | 2.000 | 7.387 | 10.869 | 2.70 |
| wm-bloom-2 | 564.85 | 1852.90 | 0.500 | 5.887 | 10.156 | 23.70 |
| wm2-2 | 495.54 | 1842.03 | 1.000 | 6.387 | 10.981 | 0.56 |

## 1,000,000 secrets

Intel(R) Xeon(R) Platinum 8370C CPU @ 2.80GHz, 2.5 MiB (2 instances) L2, 48 MiB (1 instance) L3.

| Profile | 1 worker MiB/s | 4 workers MiB/s | Shift MiB | Full index MiB | Mean shift | Zero shift % |
|---|---:|---:|---:|---:|---:|---:|
| wm-bloom | 169.20 | 552.89 | 4.000 | 58.156 | 6.839 | 51.34 |
| wm2 | 83.29 | 527.97 | 8.000 | 62.156 | 7.963 | 6.46 |
| wm4-small | 79.30 | 461.14 | 8.000 | 62.156 | 7.867 | 8.93 |
| wm-bloom-2 | 143.13 | 458.22 | 4.000 | 58.156 | 7.292 | 47.57 |
| wm2-2 | 72.18 | 447.61 | 8.000 | 62.156 | 8.542 | 4.02 |
| wm4 | 81.43 | 319.24 | 16.000 | 70.156 | 9.050 | 6.28 |
| wm8 | 70.39 | 307.85 | 16.000 | 70.156 | 7.867 | 8.93 |

See `summary.json` for all measured configurations and the Actions artifacts for per-repeat samples.

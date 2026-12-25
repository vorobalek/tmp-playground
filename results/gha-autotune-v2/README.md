# Adaptive Wu–Manber benchmark (2026-12-25)

[GitHub Actions Linux run](https://github.com/vorobalek/tmp-playground/actions/runs/51753979602) · [Windows package](https://github.com/vorobalek/tmp-playground/releases/tag/windows-benchmark-40f2fca)

Each job got 4 logical CPUs / 2 reported physical cores; all measurements use the latter. Independent 128 MiB synthetic holdout, median of 3 batches >=100 ms, 110 expected hits verified with checksum. Each size ran on a different CPU; compare profiles within a row, not scaling between rows. Index memory is allocated logical structure bytes, not process memory. Full tuning uses a 64 MiB synthetic corpus, 24 geometry trials, 5 finalist batches >=200 ms, cache disabled.

| Secrets | CPU | One cursor MiB/s | Previous profile MiB/s | Cursor-only auto MiB/s | Full auto MiB/s | Full/prior | Prior / auto index MiB | Calibration wall seconds |
|---:|---|---:|---:|---:|---:|---:|---:|---:|
| 10000 | Intel(R) Xeon(R) 6973P-C | 1468.31 | 5296.13 | 5033.41 | 8261.53 | 1.56x | 0.66 / 0.79 | 39.3 |
| 100000 | AMD EPYC 7763 64-Core Processor | 810.57 | 1829.59 | 1793.74 | 3012.59 | 1.65x | 6.39 / 7.39 | 65.2 |
| 1000000 | Intel(R) Xeon(R) 6975P-C | 327.81 | 949.82 | 1086.48 | 2792.06 | 2.94x | 62.16 / 97.59 | 114.2 |

All 1504 sanitized correctness configurations passed, as did native tuning correctness and portable Windows AVX2 smoke (9 measurements, 0 skips). Zen 5 binary compiled and static import check passed, but runner did not support runtime execution. All five executables and ZIP integrity verified in publish job. These are synthetic, finite-search results, not guarantees of performance/optimality on real corpora.

Raw calibration JSON artifacts remain attached to the Actions run. `summary.json` stores the selected data parsed from job logs.

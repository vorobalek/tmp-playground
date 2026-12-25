SCANNER BENCHMARK - WINDOWS 11 x64 (PORTABLE, WM ONLY)
====================================================

Extract the ENTIRE ZIP into a writable folder.
Double-click run-benchmark.cmd, or run benchmark.exe in PowerShell.
No installation, admin rights, Python, compiler, MSYS2, third-party runtime
DLLs, or Internet access are required. The launcher uses its own directory.

  benchmark.exe                  full suite, both builds on supported CPU
  benchmark.exe --mode quick     shorter samples, 10k and 100k secrets
  benchmark.exe --mode smoke     fast correctness check
  benchmark.exe --only avx2      generic x86-64-v3 build only
  benchmark.exe --only zen5      AMD Zen 5 only (checked prior to launching)
  benchmark.exe --no-tune-cache  force fresh calibration
  benchmark.exe --help           all options

Full suite: 10k, 100k and 1m stress-size synthetic secrets; 128 MiB independent
holdout corpus, 3 timed batches of at least 100 ms, 1 warmup. Each batch reuses
a persistent worker pool and reports the mean time per complete scan.
Both binaries use identical fixture seeds, compiler, crypto and algorithm
implementation. No real repositories or secrets are read.

Stage 1: Wu-Manber geometries, 1/2/4/8-bit shifts, confirmation layouts,
cache budgets, multi-probe shifts, anchor/block lengths and cursor sweeps.
Uses all available PHYSICAL cores unless --max-workers limits them.
Stage 2: adaptive calibration: 24 distinct geometries (up to 144 combined
cursor configurations), successive halving, finalists on a different
synthetic corpus. Minimum screen/semifinal/final duration 20/100/200 ms.
Five final batches plus bounded rechecks of close candidates.
Stage 3: best profile scales over physical cores and logical CPU subsets,
including L3-aware placement if discovered. SMT tests are for comparison;
the default scanner uses physical cores. Identical masks are measured once.
These are affinity masks, not per-thread pinning. SMT BIOS is not changed.
This is a staged benchmark, not an exhaustive cross product.

Results under results/ (use --output to change):
  avx2.csv, zen5.csv        tabular measurements
  avx2.json, zen5.json      full plans, CPU sets, timing, hits and memory
  *-tuning-*.json           calibration trace (cache_hit true on reuse)
  tuning-cache/            portable cached synthetic profiles only
Use --no-tune-cache if you want a fresh race on every run. No secret values,
fingerprints, real input or input digests are written to the profile cache.

Every pass verifies all expected hits AND the position/ID checksum.
Throughput excludes corpus/registry generation, index and pool construction.
Index size is logical allocated structure bytes; working set/private bytes
are process snapshots, and peak working set is cumulative over the process.
Memory infeasible configurations are marked skipped. Default index budget
2 GiB; process memory may exceed that due to fixture/registry buffers.
Full mode takes longer than the previous package because measurements have
a minimum duration. Leave the machine idle. Ctrl+C stops; CSV retains
completed measurements. JSON is finalized on normal exit. Existing result
filenames are overwritten on rerun; specify --output to preserve old runs.

Examples:
  benchmark.exe --sizes 10000,100000
  benchmark.exe --only zen5 --sizes 100000 --no-tune-cache
  benchmark.exe --profiles wm2,wm4,wm-full-auto --cursors 1,2,4,8,16,32
  benchmark.exe --max-workers 8 --sample-min-ms 200 --tune-min-ms 500
  benchmark.exe --no-scale --no-autotune
Profiles: wm2,wm-packed,wm-flat,wm-q5,wm-q6,wm8,wm4,wm4-small,wm2-2,
wm-bloom,wm-bloom-2,wm-anchor24,wm-anchor32,wm-full-auto.

scanner-avx2.exe and scanner-zen5.exe are normal CLI engines, run --help.
They need an RKS3 registry prepared by a trusted producer; portable benchmark
does not need any registry file. Other search algorithms have been removed.

Build: MinGW-w64 GCC, statically linked libcrypto and C++ runtime.
AVX2 = x86-64-v3; Zen 5 = -march=znver5. The launcher checks CPU/OS feature
compatibility. If Windows Actions runner is not Zen 5, only AVX2 is
runtime-smoke-tested; both binaries are compiled and DLL imports checked.

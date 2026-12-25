SCANNER BENCHMARK - WINDOWS 11 x64 (PORTABLE)
===========================================

Extract the ZIP into a writable directory. Double-click run-benchmark.cmd,
or run benchmark.exe from PowerShell. No installation, admin rights, Python,
compiler, MSYS2, or third-party runtime DLLs are required. Internet is not used.
The launcher changes the child working directory to the extracted folder.

  benchmark.exe                  full suite, both builds on supported CPU
  benchmark.exe --mode quick     smaller corpus and 2 secret counts
  benchmark.exe --mode smoke     fast correctness/sanity check
  benchmark.exe --only avx2      generic x86-64-v3 build only
  benchmark.exe --only zen5      AMD Zen 5 build only (checked before launch)
  benchmark.exe --help           options

Full suite: 10k, 100k and 1m synthetic secrets; 128 MiB independently generated
holdout corpus, 3 timed repeats, 1 warmup. Both builds use identical RNG seeds,
known injected matches, compiler, crypto library and algorithm implementation.
Neither reads user repositories nor any real secrets.

Stage 1: RK packed/bitmap/flat/load, RK + filter layouts/probes, Wu-Manber
variants, shift table bits/budgets/probes/block sizes and all configured cursor
counts per Wu-Manber profile, compact/dense Aho-Corasick plaintext controls.
Runs at full available physical cores (limited by --max-workers).
Stage 2: native WM automatic calibration on a separate 16 MiB synthetic
corpus, evaluated on the holdout. Calibration trace is returned separately.
Stage 3: best measured profile for each algorithm family (RK, RK-filter, WM,
AC) scales over powers of two and all available CPUs; physical/logical workers
and L3-cache-aware spread/compact placements when topology is available.
Identical CPU sets are measured once. Worker processes inherit the chosen
process affinity mask; individual threads are not pinned to particular CPUs.
For a Ryzen 9 9950X this normally covers 1,2,4,8,16 physical cores and 32
logical CPUs with other cache-aware subsets; no SMT BIOS change is made.
This is a staged benchmark, not an exhaustive cross product.

Results are saved under results/ (use --output to change):
  avx2.csv, zen5.csv       tabular results (one row per measurement/skip)
  avx2.json, zen5.json     full plans, CPU sets, timings, hits, memory
  *-tuning-*.json          native autotuner geometry sweep and selected plan
Each measured result validates hits AND the order-independent position/id
checksum against the generated injections, including warmup.
Scan throughput excludes fixture/registry generation, index building and
calibration; worker creation is included. Index size is logical allocated
data structure bytes; working set/private bytes are process snapshots,
and peak working set is cumulative over that worker process, NOT per case.
Memory-infeasible configurations (notably dense AC at large sizes) are marked
skipped, rather than allocating unbounded memory. Default index budget: 2 GiB.
Process memory can exceed that index budget due to fixture/registry buffers.
A full run can take several minutes or longer. Leave the machine idle.
Stop with Ctrl+C; CSV has completed observations; JSON is finalized on normal
exit. Existing output filenames are overwritten on rerun; use --output.

Examples:
  benchmark.exe --sizes 10000,100000 --mib 64 --repeats 5 --max-workers 16
  benchmark.exe --profiles wm2,wm4,wm-full-auto --cursors 1,2,4,8,16,32
  benchmark.exe --memory-limit-mib 4096 --output results-large
  benchmark.exe --only avx2 --no-scale --no-autotune
All flags are optional. Profile names: rk-auto,rk-bitmap,rk-flat,rk-compact,
rkf-auto,rkf-bitmap,rkf-2,rkf-4,wm-auto,wm-bitmap,wm-q4,wm-q6,wm8,wm4,
wm4-small,wm2,wm2-2,wm-bloom,wm-bloom-2,ac-compact,ac-dense,wm-full-auto.

The scanner-avx2.exe and scanner-zen5.exe are the normal CLI engines; use
--help to inspect individual algorithm parameters. Their registry protocol
still requires a trusted producer; they are not a real-secret catalog builder.
The benchmark itself needs no registry file or plaintext secret catalog.

Build: MinGW-w64 GCC, static libcrypto and C++ runtime. AVX2 = x86-64-v3;
Zen 5 = -march=znver5. The launcher checks CPU/OS feature compatibility before
starting optimized binaries. The Windows Actions runner may not be a Zen 5;
in that case only the AVX2 build is runtime-smoke-tested on CI. Both binaries
are built and checked for non-system DLL imports. Neither is an installer.

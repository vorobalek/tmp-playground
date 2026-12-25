# Known-secret scanner — Wu–Manber
Native C++20 exact byte-substring search for a **known** catalog. The only
remaining search algorithm is Wu–Manber with conservative packed block shifts,
a polynomial anchor fingerprint and HMAC-SHA256 confirmation. Previous
algorithm experiments are preserved in Git history and `results/`. No regex,
format heuristic, or entropy test is needed for matching.

## Build and test
```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
python3 test.py
python3 test_tuning.py
python3 benchmark_autotune.py --size 100000 --workers 4
```
Python is only a development/fixture dependency. The Windows release is a
portable native package; see [portable/README.txt](portable/README.txt).

## Memory and thread safety CI
`Scanner memory and thread safety` runs independently on engine/test changes,
on push and pull request, and can be started manually. The Linux harness uses
the actual production engine (not a mock scanner).

- ASan/UBSan/LSan: 10,000 index rebuild/destruction cycles in one process,
  across all confirmation layouts and shift widths, plus malformed-registry
  exception unwinding.
- ASan/UBSan/LSan: 10,000 scans of a reused 100,000-secret index and pool.
  Full 1 MiB scans, short/empty inputs and varying cursor counts are checked
  against known hit counts and checksums.
- Both monitor live allocated bytes after warmup (64 KiB growth budget) and
  stable thread count; RSS is recorded for context, not treated as proof of
  leaks because allocators can retain freed pages. LSan runs explicitly and
  at process exit.
- Separate TSan build: 500 index rebuilds, 2,000 pool reuse iterations and
  200 pool lifecycle rounds, including concurrent independent pools on one
  immutable index and exception propagation/recovery. The reuse job also
  runs 100 lifecycle rounds. No sanitizer errors are ignored.

Run locally on Linux:
```sh
python3 tests/run_stress.py --sanitizer address --mode rebuild --iterations 10000
python3 tests/run_stress.py --sanitizer address --mode reuse --iterations 10000
python3 tests/run_stress.py --sanitizer thread --mode race --iterations 2000
```
These tests catch exercised defects, not every possible leak/data race.
Third-party libcrypto is linked from the runner and is not itself built with
TSan instrumentation.

## Layout
- `src/config/`: validated CLI options and resolved plan.
- `src/platform/`: CPU topology, cache sizes and process affinity.
- `src/core/`: interface, factory, reusable worker executor and partitioning.
- `src/algorithms/wu_manber/`: block shifts and interleaved cursors.
- `src/index/`: immutable confirmation index and packed shift filter.
- `src/io/`: bounded binary registry reader.
- `src/tuning/`: synthetic catalog, successive-halving tuner, profile cache.

The interface/factory are retained for testability and future extensions, not
virtual dispatch inside the hot byte loop. One shared immutable index serves
all workers/cursors. CPU affinity is an allowed CPU set, not per-thread
pinning. The persistent thread pool is created once after affinity selection
and reuses the same threads for scans; results are merged synchronously.
Workers own disjoint starting-position ranges, including matches that end
beyond a shard boundary. Results use position/candidate IDs, not secret text.

## Scanner CLI
```sh
build/scanner --plan --secret-count 100000 --min-secret-bytes 32
build/scanner --calibrate --secret-count 100000 --min-secret-bytes 32 \
  --secret-length-histogram 32:70000,40:30000 --core-limit 4
```
The producer must use the returned geometry to build an RKS3 registry before
launching the scanner with those args, input path and registry on stdin.
Changing the geometry cannot be inferred from a preexisting fingerprint-only
registry. The scanner never accepts a plaintext catalog.

| Flag | Meaning |
|---|---|
| `--algorithm wm` | Optional compatibility spelling; only WM remains |
| `--hyperthreading on\|off` | **off by default**, selects physical cores; explicit on allows SMT siblings |
| `--core-limit N` | Maximum workers in selected CPU set; 0 = all |
| `--no-affinity`, `--allow-unknown-topology` | Opt-outs; default physical selection falls back to available logical CPUs if topology cannot be discovered, explicit off refuses unknown topology unless allowed |
| `--anchor-bytes N`, `--min-secret-bytes N`, `--max-secret-bytes N`, `--base ODD` | Polynomial anchor dimensions; anchor clamped to declared minimum |
| `--index-layout packed\|bitmap\|flat` | Confirmation table representation; default bitmap |
| `--slots auto\|N`, `--target-load auto\|F`, `--id-bits auto\|N` | Confirmation capacity and packed record ID size |
| `--cache-l2-bytes N`, `--cache-l3-bytes N`, `--l3-budget-percent N` | Topology overrides and hot shift-table cache budget |
| `--wm-block-bytes N`, `--wm-slots auto\|N`, `--wm-shift-bits auto\|1\|2\|4\|8`, `--wm-probes N` | Shift geometry (default q=4, 2 bits, 1 probe) |
| `--wm-load F`, `--wm-table-load F` | Shift/confirmation target loads |
| `--cursors-per-thread auto\|N` | 1–32 interleaved independent cursors, default 1; auto tunes on the real input with unchanged geometry |
| `--index-memory-limit-mib N` | Index allocation estimate limit, default 2048 |
| `--repeats N`, `--warmup N`, `--sample-min-ms N` | Benchmark batches (0 means a single pass, otherwise average scan time over repeated validated passes) |
| `--diagnostics` | Shift diagnostics after samples, not timed |

All shift collisions are handled conservatively: encoding rounds the safe
shift down; multiply probed slots similarly cannot skip a match. A zero shift
is a candidate, not a match; full-secret HMAC and length confirm each matching
anchor. The 1-bit WM shift table is an inverted Bloom-style prefilter, not a
separate search algorithm. The bitmap confirmation layout stores occupancy,
rank and compact occupied slots; full fingerprints and tags remain in records.
Logical index sizes do not guarantee residence in a CPU cache. No unmeasured
claim of a universal optimum is made.

## Adaptive calibration

`--calibrate` runs entirely on synthetic patterns. Optional
`--secret-length-histogram LENGTH:COUNT,...` contains only aggregate lengths
(up to 255 bytes per distinct length; total must equal count and smallest length
must equal the declared minimum). Without it the generated length distribution
is an approximation. No actual secrets or their fingerprints are required.

Default search budget: **24 distinct geometries**, up to 6 cursor counts each.
Resolve geometry candidates from axis probes and seeded randomized joint
combinations; deduplicate resolved plans. Group by geometry so one index is
in memory at a time. Explicit options constrain the search.

1. Screen each combination with a warmed repeated batch of at least 20 ms.
2. Retain the fastest quarter plus bounded uncertain neighbors; measure them
   twice at at least 100 ms.
3. Race finalists and baseline on a different synthetic corpus with at least
   five 200 ms batches each. Recheck close/noisy finalists and combine results.
4. Prefer the smallest measured index among finalists within 3% of the
   fastest median, then fewer cursors, then throughput.

All measured scans compare hit count and position/ID checksum to a reference;
the external Python benchmark separately checks against known injected
matches. The separate portable benchmark uses a third corpus. Measurements
include worker synchronization but not pool creation or registry building.
`--cursors-per-thread auto` races on representative contiguous windows from
the beginning, middle and end of the real input, with immutable index and
a separate untimed setup cost. Actual scans still cover the entire input.

Options: `--tune-mib` (128), `--tune-trials` (24 geometries, max 128),
`--tune-repeats` (5 final batches), `--tune-min-ms` (200 final batch minimum),
`--tune-tolerance-percent` (3). Stages scale the batch duration with
`--tune-min-ms`. Total time depends on CPU, catalog and build cost.
A bounded empirical race is not an exhaustive mathematical optimum.

### Profile reuse
`--tune-cache DIR` (default `.scanner-tuning` under the working directory)
stores geometry, cursor count and **synthetic performance metadata only**.
Keys are SHA-256 digests of public CPU/model/cache/topology/build identifiers,
aggregate dimensions/length histogram and tuning constraints. No raw secret,
anchor fingerprint, HMAC, content sample or real-code digest is saved.
Malformed/unreadable profiles are ignored. Use `--no-tune-cache` for clean
experiments. Runtime actual-input cursor tuning intentionally does not persist:
the input may have changed even if catalog/CPU dimensions have not.
The output JSON records cache hit, actual number of distinct geometries,
number of combinations, per-stage samples, baseline/winner and replayable args.
Calibration cache is an optimization, not a trust boundary; use a private
directory and invalidate after workload or binary changes.

## Registry protocol RKS3 (little endian)
The **trusted producer** prepares the registry using exactly the resolved
plan; for tests use the synthetic `fixture.py`. Header:
- ASCII `RKS3`, count u32, anchor width u32, base u64, WM block width u32,
  WM slot count u64, WM bits u32, WM probes u32, HMAC key length u32, key bytes.
- Count records: polynomial anchor u64, secret length u32, HMAC-SHA256
  32 bytes.
- Packed shift table: ceil(WM slots * bits / 8) bytes, encoded conservatively.

The polynomial fingerprint is **not cryptographically secure**. The producer
must transmit registry records privately, e.g. via a local pipe, not persist
them unencrypted. The HMAC key is sensitive and must be protected. This demo
does not implement a production secret store, process hardening, secure
zeroization or key distribution. Avoid passing real registry material to
untrusted runners or logs. Synthetic calibration uses a fixed public test key.

## Benchmarks
```sh
python3 benchmark_autotune.py --size 100000 --workers 4
python3 run.py --sizes 10000 100000 --hyperthreading off --profiles wm2 wm4 wm-anchor32 --cursors 1 4 8 16
```
Linux GitHub Actions validates 10k, 100k and 1M (stress) catalogs on separate
128 MiB holdout inputs. Windows builds AVX2 and Zen 5 variants and publishes
a portable release after import and smoke checks. Historical results use
different worker selection and timing methodology; compare within a run.

# Known-secret scanner engine (C++20)

A benchmark of deterministic, exact byte-substring matching against a known catalog. All
fingerprint modes operate on a memory-only registry of polynomial anchor fingerprints
and full-secret HMAC-SHA256 tags; raw secret strings are not sent to these modes.
AC is a plaintext performance control. Only generated fake secrets are used in CI.

[Previous C++/Rust/C# implementations and benchmark instructions](https://github.com/vorobalek/tmp-playground/tree/261edc7e97ea38816d1391d785a3dbdab1262b41)
remain available in Git history; the [Ryzen 9950X results](results/ryzen-9950x)
are preserved, not reinterpreted as measurements of this revision.

## Architecture

```
src/
  algorithms/
    aho_corasick/       # compact trie or dense DFA
    rabin_karp/         # rolling polynomial hash, optional Bloom prefilter
    wu_manber/          # conservative block shifts and exact HMAC confirmation
  cli/                  # native entrypoint
  config/               # launch options, cache-aware planning
  core/                 # interface, factory, parallel executor
  index/                # fingerprint table, Bloom filter, packed shift filter
  io/                   # binary registry parsing
  platform/             # guest CPU/cache detection and affinity
  tuning/               # native measured cursor and synthetic geometry calibration
```

The immutable index is shared across worker threads. Input shards own starting
offsets, while every search can read past a shard boundary to complete a match.
Runtime virtual dispatch occurs once per shard; search loops are specialized at
compile time. Root Python scripts are synthetic fixture/benchmark/test tooling.

## Build and run

Linux: a C++20 capable GCC, Python 3.9+ (3.10 recommended), OpenSSL development headers,
and optionally CMake. On Windows, the previous test used MinGW-w64; provide GCC and
OpenSSL in the environment (or build natively via CMake with OpenSSL configured).

```bash
python3 test.py
python3 run.py --sizes 10000 100000 --mib 128 --repeats 5 --blocks 2
python3 run.py --sizes 1000000 --hyperthreading on --core-limit 4 --profiles rk-auto rk-bitmap rkf-auto wm-auto ac-compact
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

The native executable, not Python, resolves CPU settings and algorithms:

```bash
build/scanner --plan --algorithm rk --secret-count 10000 --index-layout bitmap --hyperthreading off --core-limit 2
build/scanner --help
```

To actually scan, supply `--input FILE` and pipe the corresponding binary registry to
stdin (below). `--plan` reports the negotiated settings first so a trusted producer
can construct the registry, including the appropriate minimum secret length.

### Runtime options

| Option | Meaning |
|---|---|
| `--algorithm rk\|rk-filter\|wm\|ac` | Search implementation |
| `--cursors-per-thread auto\|N` | 1..32 independent search cursors per WM worker; default 1; auto tests a bounded initial input sample; non-WM currently supports only 1 |
| `--calibrate` | Native synthetic WM calibration; requires count and catalog minimum length, emits reusable JSON args |
| `--tune-mib N`, `--tune-trials N`, `--tune-repeats N`, `--tune-tolerance-percent N` | Calibration sample MiB (16), distinct geometry trial limit (20), repetitions (3), speed tolerance (3%) |
| `--hyperthreading on\|off` | Logical CPUs or one logical CPU per visible physical core |
| `--core-limit N` | Maximum worker count; 0 = all in that CPU set |
| `--no-affinity` | Do not restrict process affinity |
| `--allow-unknown-topology` | Permit fallback if physical CPU topology unavailable |
| `--index-layout packed\|bitmap\|flat` | 32-bit slots; compressed occupancy/rank table; baseline full keys |
| `--slots auto\|N`, `--target-load auto\|F` | Override capacity (power of two) or desired occupancy; mutually exclusive |
| `--id-bits auto\|N` | Bits used for record IDs in packed slots; remaining bits are tags |
| `--anchor-bytes N`, `--min-secret-bytes N`, `--max-secret-bytes N`, `--base N` | Anchor size, declared catalog min/max, polynomial base |
| `--cache-l2-bytes N`, `--cache-l3-bytes N` | Override discovered cache sizes |
| `--l2-budget-percent N`, `--l3-budget-percent N` | Fraction of each cache budgeted to hot index |
| `--l2-load F`, `--l3-load F`, `--tight-load F`, `--spill-load F` | Auto table occupancy targets, default 0.10/0.20/0.25/0.40 |
| `--filter-bits-per-entry N`, `--filter-words auto\|N`, `--filter-probes N`, `--filter-table-load F` | Blocked Bloom configuration and confirmation index load |
| `--wm-block-bytes N`, `--wm-slots auto\|N`, `--wm-shift-bits auto\|1\|2\|4\|8`, `--wm-probes N`, `--wm-load F`, `--wm-table-load F` | Shift-table slot count, bits per slot, hash probes, block width and confirmation index load |
| `--ac-layout compact\|dense`, `--ac-dense-depth N` | AC layout and number of initial dense depth levels |
| `--index-memory-limit-mib N` | Estimated index construction budget (not process RSS cap) |
| `--repeats N`, `--warmup N`, `--diagnostics` | In-memory timing and separate untimed WM mean shift/zero-shift stats and Linux peak RSS |
| `--plan` | Print resolved configuration; no file or registry access |

Default cache policy uses the cache size reported by the **guest** OS, not the
host's advertised total L3. For RK, try a sparse table in L2, then L3, then a
tighter table before spilling to memory. A power-of-two capacity enables cheap
masking. The bitmap layout uses one occupancy bit per slot, one 32-bit prefix
rank per 64 slots, and four bytes per **occupied** slot; empty slots require no
record bytes. A miss at an empty slot consults only the occupancy bitmap.
The index is static after construction. The complete record catalog (length,
full 64-bit anchor, 256-bit HMAC, collision chain) is consulted only on candidates.

The blocked Bloom filter is a deterministic negative test: one word access,
with one or more bits per anchor. False positives cause exact lookup, never a
missed anchor.

Wu–Manber computes a conservative shift from the minimum over all q-grams
mapped to each bucket. A smaller shift can cost time but cannot skip a match.
The new packed **shift filter** generalizes this to Bloom-style multi-probe
filters:
- 8 bits: original byte-per-slot shift table.
- 4 bits: exact shifts for maximum shift <=15, otherwise round down.
- 2 bits: four conservative shift levels (0, 1, midpoint, maximum for long anchors).
- 1 bit: inverted Bloom membership of all anchor q-grams. A definite absence
  permits the maximum shift; a possible presence requires checking the anchor.
- Multiple probes: insert each q-gram's quantized shift as a minimum into every
  corresponding bucket. Lookup uses the **maximum of those minima**. Every
  bucket associated with a real q-gram holds a shift no larger than that q-gram's
  true shift, so taking their maximum is still safe. False positives only reduce
  the allowed shift. Probe indices are based on an odd step from the same hash.

The planner sizes the shift table by **bytes** rather than number of slots, so
packed modes may increase logical capacity at the same cache budget. The
explicit `--wm-shift-bits auto` chooses 4 when exact, otherwise 8.
The baseline default remains 8 until benchmarks establish an alternative.
None of these strategies assumes a secret format or uses textual heuristics.
An independent diagnostic traversal counts shift operations and zero shifts;
it is excluded from timed scans. On Linux the peak RSS includes input, index
construction, allocator overhead and other process memory.

### Interleaved cursors (Wu–Manber)

`--cursors-per-thread 1..32` splits each CPU worker's owned input range
into disjoint subranges. A cursor owns match starting offsets; it can read
past its own range to confirm a match. A worker stages hashes for each active
cursor, issues their independent shift-table reads, then advances or confirms
the matching anchors. Completed cursors are compacted; a single remaining
cursor uses the original serial search loop. No additional threads are
created, and every cursor shares the same immutable indexes. Temporary
cursor state occupies bounded stack space rather than duplicating the index.

The `--diagnostics` traversal sequentially replays the same worker/cursor
partitions and records steps, zero shifts, and total eligible positions after
timing. Cursor bandwidth improvements are not inferred from cache counters;
measure with `perf` on supported hardware for actual miss/latency counters.

```bash
build/scanner --plan --algorithm wm --secret-count 1000000 --hyperthreading on --core-limit 4 --cursors-per-thread 8
python3 run.py --sizes 10000 100000 --profiles wm8 wm2 wm-bloom --workers 1 2 4 --cursors 1 2 4 8 16
```

### Native autotuning

Two distinct modes are available. With an already-built real registry,
`--cursors-per-thread auto` measures 1/2/4/8/16/32 independent cursors on a
bounded prefix of the input (default 16 MiB). This reuses the immutable index,
checks results against the same reference traversal, and executes the final
full scan with the selected cursor count. Calibration time is excluded from
the reported scan timing. The `--plan` response reports the auto flag with
an initial cursor count of 1; the execution response reports the chosen count.
Empty input or input shorter than the anchor retains one cursor.

```bash
build/scanner --calibrate --secret-count 100000 --min-secret-bytes 32 --hyperthreading on --core-limit 4
```

Full calibration runs entirely in C++ on a deterministic synthetic catalog of
the requested count and a synthetic corpus. It does not read real secrets,
registries, or repository files. The planner empirically sweeps cursor counts,
anchor size, q-gram width, shift bits, cache budget, index layout, confirmation
table load and probe count with a bounded coordinate search. It respects any
explicit numerical or layout overrides; infeasible candidate geometries are
skipped. Among measured candidates within the speed tolerance it favors the
smaller index and then fewer cursors. A final cursor sweep is performed on the
selected geometry. This is empirical configuration tuning, not a heuristic
used to reject candidate secrets.

The JSON contains `plan`, reusable `args`, all trial measurements, and
selected speed. Send those args to `--plan` and regenerate the **actual**
fingerprint registry in the trusted catalog producer, then use them for the
scan. The engine cannot rebuild a different anchor or shift configuration
from a fixed fingerprint-only registry. No key, raw token or fingerprint is
written to calibration output. Only metadata may be stored for future runs
on the same host/count/length/worker class. Calibration builds one temporary
index at a time; it also uses synthetic HMAC records, input and a temporary
registry in memory. The index-memory-limit is not a total process RSS limit.

`benchmark_autotune.py` measures the selected configuration on a separate
Python-generated 128 MiB corpus, comparing the baseline, preceding manually
selected cursor profile, runtime cursor-only auto and full native calibration.
Because secret distributions, actual code, CPU sharing and VM scheduling
differ, the selected profile is not guaranteed to be fastest on all inputs;
explicit overrides remain available. Calibration is not free, so amortize
full geometry tuning across repository scans when host/count/length are stable.

`primary_hot_bytes` estimates the frequently probed bitmap, Bloom or shift table;
`hot_bytes` includes its confirmation hash table and `index_bytes` measures
logical index storage including records. AC hot bytes are unknown (dependent on
input); logical bytes are measured. Vector capacity/allocator overhead and
temporary construction allocations are not RSS. Cache fit is a sizing policy,
not proof of residency or measured cache misses. The OS may share cache with
other processes/VMs. Linux uses the first allowed CPU's cache; Windows presently
supports one processor group, sufficient for the 9950X. CPU topology in a VM
may not reflect the physical host. The worker affinity mask restricts scheduling
to the chosen CPU set.

### Registry protocol and security boundary

Little-endian binary stdin:
- Fingerprints: ASCII `RKS3`, count u32, anchor width u32, base u64, WM q u32,
  WM slot count u64, WM bits u32, WM probes u32, HMAC key length u32, key bytes; then count records
  (anchor u64, secret length u32, HMAC-SHA256 32 bytes). If WM, append
  packed shift codes, low-order slot first (ceil(slots * bits / 8) bytes). Non-WM registries use zero for q, slots, bits and probes. See fixture.py for synthetic producer.
- AC: ASCII `ACS2`, count u32, then records (length u32, raw bytes).

A real vault-side producer must decrypt secrets only in trusted memory, build
a fresh registry and deliver it over an authenticated channel. Do not persist
polynomial fingerprints, WM shifts, raw secrets, or keys to disk. The fixture key
is deliberately public and only for fake input. A compromised process/RAM can
still expose sensitive fingerprints and keys. HMAC is cryptographic confirmation
with negligible collision probability, not mathematically collision-free string
comparison. A malicious/corrupt untrusted WM registry could hide matches; trust
and authenticate the registry. Key management, memory locking/zeroization,
production findings, streaming repository I/O and vault integration are not
implemented by this benchmark. AC encodes the raw patterns and is not
equivalent to the fingerprint-only security design.

### Benchmark

`run.py` generates the same pseudorandom code-like corpus for every algorithm,
injects known matches (including at partition boundaries and a prefix-only
decoy), verifies count and position checksum every pass, and reports median
MiB/s, min/max, construction time, index bytes, CPU set and resolved parameters.
Results JSON, including shift diagnostics and peak RSS on Linux, is uploaded per CI job; synthetic files/registries are not uploaded.
Times include worker creation/join, exclude reading input and building the index.
CI now validates native calibration and its holdout performance on 10k, 100k and 1M secret catalogs. Earlier algorithm, shift-filter and cursor results remain under results/.
`test.py --sanitize` runs ASan/UBSan correctness cases in CI.

# Temporary throughput playground

Synthetic benchmark only. No real credentials or private source code.

## Ryzen 9 9950X benchmark archive

[Scaling and index tuning](results/ryzen-9950x/scale.html) · [Original 10k comparison](results/ryzen-9950x/report.html) · [All measurements and methodology](results/ryzen-9950x/README.md)

Download the HTML files and open them locally for sortable tables. Both reports are standalone. GitHub also renders the [baseline CSV](results/ryzen-9950x/scale.csv).

Best median throughput in MiB/s on 32 logical CPUs after tuning packed Rabin–Karp capacity, 128 MiB synthetic corpus, Windows 11 Hyper-V with 16 GiB RAM. Each engine ran five shuffled blocks of five timed scans after two warmups per block.

| Patterns | Packed slots | Rabin–Karp | Aho–Corasick |
| ---: | ---: | ---: | ---: |
| 10,000 | 131,072 | 7,283 C++ | 5,013 Rust dense |
| 100,000 | 524,288 | 4,268 C++ | 3,124 C++ compact |
| 1,000,000 | 4,194,304 | 2,794 Rust | 2,202 Rust compact |

The million-pattern dense automaton was measured separately and excluded from the shuffled repeat. The original table sizing favored Aho–Corasick at all three sizes. Changing the number of slots reversed the result, so these measurements do not establish a universal crossover count.

## Run (Linux / WSL)

Dependencies: Python 3, GCC/g++, system OpenSSL development library, rustc, .NET SDK 8+.
The benchmark uses identical input, Rabin–Karp (16-byte prefix, base 131, wrapping uint64 arithmetic), identical flat and packed hash tables, and HMAC-SHA256 (only on matching rolling fingerprints).

    python3 run.py

Runs a matrix over worker counts, physical-core and logical-CPU affinity, all four index layouts and all three languages. To choose the worker budget for one language and layout:

    python3 run.py --languages rust --layouts packed --hyperthreading off --core-limit 16
    python3 run.py --languages rust --layouts packed --hyperthreading on --core-limit 32

Replace rust with cpp or csharp. The limit is interpreted as physical cores with HT off (one visible logical CPU per core), or logical CPUs with HT on. Both are restricted to CPUs available to the process. This controls CPU affinity and worker count, not BIOS or OS SMT settings. The runner prioritizes distinct cores before siblings. Without visible topology or affinity, it reports a warning and cannot reliably distinguish physical cores from SMT. WSL/VM topology may not reflect underlying host cores.

Additional flags: --mib 128, --repeats 3, --warmup 1, --workers 1 2 4 8, --dotnet-tfm net8.0. When both HT selection and core limit are given, it tests that capped worker count by default. Results written to results.json. Native CLI arguments are data.bin - repeats warmups workers flat|packed|compact|dense. The harness sends the synthetic binary index over stdin and controls affinity. No index file is written.

## Measured kernel

- 10,000 synthetic secrets, lengths 24, 32, 40 bytes.
- Deterministic prefix anchor; **no heuristic**; searches all starting offsets. Inputs only contain synthetic test content.
- 110 true matches and 114 HMAC checks, with first/last positions, shared prefixes, and deliberately injected matches spanning shard boundaries. The harness checks hits and position/id checksum for every run. It also checks the exact number of HMAC verifications for RK. AC reports zero verifications.
- Partitions disjoint starting-offset ranges; workers share one read-only index, independently initialize rolling hash, read beyond the range for complete windows/candidates, and reduce local results after joining. Thread startup/join is measured; file loading, index construction, decompression, fixture generation and compilation are excluded.
- Flat hot table: 32,768 x (8-byte key + 4-byte head), 384 KiB; cold next links and records separate.
- Packed hot table: 32,768 x 4 bytes, 128 KiB; each slot has a 16-bit tag and 16-bit record ID+1, zero means empty. Verify full rolling fingerprint from cold anchor array only when tag matches. Collision chains, candidate HMAC and match counts are exact. No false negatives from tagging. Only the selected layout is built. The 16-bit ID caps this benchmark's packed format at 65,535 records.
- C++ and Rust use libcrypto; C# uses .NET HMACSHA256; no cryptography on non-matching windows. Native CPU optimizations enabled for C++ and Rust; C# Release with tiered compilation disabled. Same runner, fixture, CPU set; warmup excluded, median and min/max reported. Language order rotates between configurations.

The benchmark key is public, fictional and unsafe for production. The scanner expects contiguous byte matches, secrets >=16 bytes and trusted preprocessed test data. It is not a production security implementation; encrypted registry, short secrets, zeroization, I/O, Git blobs, streaming, real credential access and memory-safety auditing are intentionally out of scope.

The GitHub workflow runs all configurations on one hosted Ubuntu runner, prints BENCH summary lines, and uploads results.json. On a virtual runner, only visible CPU topology is known, not actual host physical cores.

## Windows x64 (one processor group)

Use native MSYS2 UCRT64 GCC, Rust, OpenSSL and Python on PATH alongside .NET SDK 8. From PowerShell in this directory:

```
python run.py --mib 128 --warmup 2 --repeats 7 --paired-smt
python boundary.py
```

The first command builds all three engines. The second checks those binaries on a separate 4 MiB fixture crossing all 31 internal boundaries at 32 workers.

Windows reports the core masks to the harness. Each process inherits its allowed CPU set, with individual worker placement left to Windows. The default logical order uses one CPU per core before siblings. On symmetric SMT2, --paired-smt adds runs filling two logical CPUs per core for even worker counts below capacity. With --hyperthreading off, omit --paired-smt. Virtual CPU placement on a host is outside this harness's control.

## Aho-Corasick control

All three engines implement the same breadth-first trie construction. The synthetic input uses the 64 ASCII characters of unpadded base64url. The 65th class sends all other input bytes to the root because none occur in these patterns. These controls accept only trusted fixture records (one length byte and 43 zero-padded bytes, lengths 16 through 43). The RK input stays separate and contains no original patterns.

- dense uses a complete DFA with 65 32-bit transitions per state.
- compact keeps full transitions for the first two levels. Subsequent states use a 64-bit child bitmap, a first-child offset and a failure link. Children are contiguous and ordered by character. Population count gives a child's offset.
- Each state inherits the output chain of its failure state. Every worker starts at the root, reads up to maxLength-1 extra bytes, and reports only matches starting in its own half-open range. No bytes are skipped.

index_bytes measures populated fields and array elements, including RK records and AC outputs. It excludes spare capacity, object and array headers, allocator overhead and build temporaries. peak_working_set is the Windows process peak in bytes, including input, runtime and construction. build_seconds measures one cold construction per process after loading serialized input, including any JIT work in that interval. Run python prepare.py separately for Python preprocessing from the same generated tokens.

python boundary.py also checks 51 overlapping matches for patterns of lengths 24, 32 and 40 in a 48-byte run over a shard boundary. On the 32-vCPU Windows setup, python recheck.py repeats five shuffled blocks at full affinity after the main matrix. It requires all engines already built and writes build/recheck.json.

## Scaling experiment on Windows x64

Use the environment described above, with 16 GiB guest RAM for the full million-pattern DFA. Run from the repository root. Generated source trees and binaries live under build/N or build/N-slots. Use a different tree or rebuild before switching between the two harnesses. Both generate compile-time constants for all engines. The original run.py remains the fixed 10k baseline.

    python scale.py --secrets 100000 --paired-smt --warmup 2 --repeats 7 --output 100k.json
    python batch_scale.py --secrets 1000000 --paired-smt --confirm --output 1m.json
    python batch_scale.py --secrets 1000000 --built --mib 4 --boundary --overlap --repeats 1 --warmup 0 --output check1m.json
    python batch_scale.py --secrets 1000000 --slots 4194304 --languages cpp --layouts packed --confirm --output tuned.json
    python shuffle_scale.py .

scale.py uses one process per CPU configuration. batch_scale.py on Windows builds a single index per language and layout and accepts additional scan commands over the same pipe. The parent applies and verifies the CPU mask before sending each command. --built requires batch binaries from an earlier batch_scale run of the same dimensions. --confirm adds five blocks of two warmups and five timed runs for the 32-worker configuration. shuffle_scale.py rebuilds standalone binaries and repeats selected layouts in shuffled blocks for 10k, 100k and 1M. It omits dense at 1M, which was separately measured in the full matrix.

Default slots are the smallest power of two >= 2N. --slots overrides this with a power of two at least 2N. N is 10000 to 1000000. The packed format uses 20 ID bits and 12 tag bits above 65535 records, with the full 64-bit rolling fingerprint and HMAC checks unchanged. The main data fixture stays byte-identical across counts by using ID 9999 at EOF. The separate 32-shard boundary fixture for N > 65536 also includes IDs 65535 and N-1. No binary polynomial index files are written.

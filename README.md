# Temporary throughput playground

Synthetic benchmark only. No real credentials or private source code.

## Run (Linux / WSL)

Dependencies: Python 3, GCC/g++, system OpenSSL development library, rustc, .NET SDK 8+.
The benchmark uses identical input, Rabin–Karp (16-byte prefix, base 131, wrapping uint64 arithmetic), identical flat and packed hash tables, and HMAC-SHA256 (only on matching rolling fingerprints).

    python3 run.py

Runs a matrix over worker counts, physical-core and logical-CPU affinity, both index layouts and all three languages. To choose the worker budget for one language and layout:

    python3 run.py --languages rust --layouts packed --hyperthreading off --core-limit 16
    python3 run.py --languages rust --layouts packed --hyperthreading on --core-limit 32

Replace rust with cpp or csharp. The limit is interpreted as physical cores with HT off (one visible logical CPU per core), or logical CPUs with HT on. Both are restricted to CPUs available to the process. This controls CPU affinity and worker count, not BIOS or OS SMT settings. The runner prioritizes distinct cores before siblings. Without visible topology or affinity, it reports a warning and cannot reliably distinguish physical cores from SMT. WSL/VM topology may not reflect underlying host cores.

Additional flags: --mib 128, --repeats 3, --warmup 1, --workers 1 2 4 8, --dotnet-tfm net8.0. When both HT selection and core limit are given, it tests that capped worker count by default. Results written to results.json. Native CLI arguments are data.bin index.bin repeats warmups workers flat|packed; use the harness for affinity.

## Measured kernel

- 10,000 synthetic secrets, lengths 24, 32, 40 bytes.
- Deterministic prefix anchor; **no heuristic**; searches all starting offsets. Inputs only contain synthetic test content.
- 110 true matches and 114 HMAC checks, with first/last positions, shared prefixes, and deliberately injected matches spanning shard boundaries. Each implementation validates identical hit counts, candidate counts and position/id checksum.
- Partitions disjoint starting-offset ranges; workers share one read-only index, independently initialize rolling hash, read beyond the range for complete windows/candidates, and reduce local results after joining. Thread startup/join is measured; file loading, index construction, decompression, fixture generation and compilation are excluded.
- Flat hot table: 32,768 x (8-byte key + 4-byte head), 384 KiB; cold next links and records separate.
- Packed hot table: 32,768 x 4 bytes, 128 KiB; each slot has a 16-bit tag and 16-bit record ID+1, zero means empty. Verify full rolling fingerprint from cold anchor array only when tag matches. Collision chains, candidate HMAC and match counts are exact. No false negatives from tagging. Both layouts are initialized but only the selected one is accessed in the scan loop. The 16-bit ID caps this benchmark's packed format at 65,535 records.
- C++ and Rust use libcrypto; C# uses .NET HMACSHA256; no cryptography on non-matching windows. Native CPU optimizations enabled for C++ and Rust; C# Release with tiered compilation disabled. Same runner, fixture, CPU set; warmup excluded, median and min/max reported. Language order rotates between configurations.

The benchmark key is public, fictional and unsafe for production. The scanner expects contiguous byte matches, secrets >=16 bytes and trusted preprocessed test data. It is not a production security implementation; encrypted registry, short secrets, zeroization, I/O, Git blobs, streaming, real credential access and memory-safety auditing are intentionally out of scope.

The GitHub workflow runs all configurations on one hosted Ubuntu runner, prints BENCH summary lines, and uploads results.json. On a virtual runner, only visible CPU topology is known, not actual host physical cores.

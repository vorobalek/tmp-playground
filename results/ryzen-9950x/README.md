# Ryzen 9 9950X · Windows 11 Pro · Hyper-V

[Scaling report](scale.html) · [10k report](report.html) · [Matrix](scale.csv) · [Capacity experiments](tuning.csv) · [10k CSV](table.csv)

Download the HTML files to sort the tables offline. Run python report.py and python scaled_report.py in this directory to regenerate the HTML and CSV files from JSON. Engine sources and reproduction commands are in the repository root.

## Data guide

- comparison.json, confirm.json, preparation.json and boundary.txt cover the first 10k comparison, randomized repeat, Python preparation and boundary tests.
- 100k.json, recheck100.json and 1m.json contain the large matrices. The million-pattern file includes extra 32-worker blocks marked by a nonzero block number. A process reuses the built index across CPU configurations in this matrix.
- check100.json and check1m.json exercise overlap, boundary and high record IDs on 4 MiB of synthetic data.
- probe*.json show C++ results around capacity changes. tune-N-SLOTS.json records packed C++ scans with explicit table sizes. shuffleN.json contains the final randomized confirmation across all languages.
- supplementary/ preserves preliminary RK-only runs, smoke and affinity checks and the **incomplete** 8 GiB million-pattern run (partial8gb.json). These files are excluded from the final reports.

The baseline 10k and 100k matrices ran with 8 GiB guest RAM. The full million-pattern run, tuning and final shuffled confirmation used 16 GiB. Windows exposed 16 cores and 32 logical processors. Hyper-V determines physical placement. Hardware cache-miss counters were unavailable.

Python 3.14.11, GCC 16.2.0, Rust 1.100.1, MSYS2 UCRT64, OpenSSL 4.1.1, .NET SDK 8.0.428. Base revision 580a369. Main corpus SHA-256 is 3fb6cea15495b126bd0e200a375e7053ceb34f9641df06d54f633e0e94c66c7b. All inputs are synthetic. Only measurements and code are archived. The generated corpus, binary indexes, toolchains and compiled binaries are excluded.

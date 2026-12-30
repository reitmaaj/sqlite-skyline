# SQLite Skyline performance and verification

At 1,024 rows, assigning all layers took 3.91 ms on the reverse chain
(previously 4,529 ms) and 3.06 ms on random four-criterion data
(previously 17.81 ms). The chain forces the previous implementation to peel
one row per pass. The new implementation binary searches single-row fronts.
Wide fronts with more than two criteria can still require quadratic work.

## Reproduce

From the repository root at this revision, with SQLite development headers
and Python 3.10+ with extension loading enabled, run the following on Linux.
Both builds use the same flags to isolate the algorithm changes.

```sh
set -eu
work=$(mktemp -d)
mkdir "$work/before" "$work/after"
git archive 00ed27fa69a63dd547c636d804c71415392a8d1f src | tar -x -C "$work/before"
cp -R src "$work/after/"
for build in before after
do
    dir="$work/$build"
    cc -std=c89 -pedantic -Wall -Wextra -Werror -fPIC -O2 -I"$dir/src" \
        "$dir/src/sqlite_skyline.c" "$dir/src/skyline_parse.c" \
        -shared -o "$dir/sqlite_skyline.so"
    python3 test/reference.py "$dir/sqlite_skyline.so"
done
python3 benchmarks/compare.py "$work/before/sqlite_skyline.so" \
    "$work/after/sqlite_skyline.so" --sizes 256 512 1024 --reps 7
python3 benchmarks/scale.py "$work/after/sqlite_skyline.so"
```

## Verification

- Both builds passed 26 shell scripts using SQLite 3.55.0 compiled with
  `SQLITE_DQS=0`. The two missing-column tests depend on CLI quoting rules.
- Each passed 2,084 checks against the independent graph and dense-rank
  reference (517 matrices and four invalid inputs, each across all four
  methods). The candidate also passed these checks under GCC AddressSanitizer
  and UndefinedBehaviorSanitizer with Python leak detection disabled.
- Every warmup and timed fetch in the comparison matched the original
  ordered rows exactly. All six SQL examples ran successfully on the candidate.

## Paired timings

Linux x86-64, AMD EPYC 9V74, GCC 14.2.0, single CPU affinity. Each build
ran in a separate in-memory SQLite connection within the same process.
The harness alternates which build runs first. Wall-clock time includes
the SQL scan, extension work and Python fetch. It excludes data generation,
insertion and loading the shared library. Sub-millisecond samples can
vary significantly on a shared host.

All paired tests use text IDs. The reverse chain ties the first 13 metrics
and improves the last at each row. Random and tied data alternate minimizing
and maximizing, with continuous values or four distinct values per column.
Both antichains return every row. The wide one places 12 constant metrics
between two conflicting metrics. The random generator uses seed 1729.

Python 3.12.16, SQLite 3.55.0, x86_64. Median of 7 full query fetches per build after one warmup, excluding setup. Speedup = before / after.

| Data | Rows | Criteria | Method | Before (ms) | After (ms) | Speedup |
|---|---:|---:|---|---:|---:|---:|
| reverse chain | 256 | 14 | skyline | 0.7835 | 0.2065 | 3.79× |
| reverse chain | 256 | 14 | skyline_layers | 65.7994 | 0.6057 | 108.63× |
| reverse chain | 256 | 14 | skyline_minimax_rank | 2.8927 | 0.2726 | 10.61× |
| reverse chain | 256 | 14 | skyline_leximin_rank | 3.4717 | 0.2548 | 13.63× |
| random | 256 | 4 | skyline | 0.9853 | 0.1560 | 6.32× |
| random | 256 | 4 | skyline_layers | 3.0544 | 0.3033 | 10.07× |
| random | 256 | 4 | skyline_minimax_rank | 0.6339 | 0.2124 | 2.98× |
| random | 256 | 4 | skyline_leximin_rank | 1.5079 | 0.2709 | 5.57× |
| antichain | 256 | 2 | skyline | 0.6460 | 0.1715 | 3.77× |
| antichain | 256 | 2 | skyline_layers | 0.6721 | 0.1764 | 3.81× |
| antichain | 256 | 2 | skyline_minimax_rank | 0.5934 | 0.1807 | 3.28× |
| antichain | 256 | 2 | skyline_leximin_rank | 0.6358 | 0.2040 | 3.12× |
| wide 14D | 256 | 14 | skyline | 1.3035 | 0.5594 | 2.33× |
| wide 14D | 256 | 14 | skyline_layers | 2.4652 | 1.1129 | 2.22× |
| wide 14D | 256 | 14 | skyline_minimax_rank | 5.4681 | 1.3747 | 3.98× |
| wide 14D | 256 | 14 | skyline_leximin_rank | 7.9632 | 1.4802 | 5.38× |
| ties | 256 | 4 | skyline | 0.2206 | 0.1344 | 1.64× |
| ties | 256 | 4 | skyline_layers | 1.7234 | 0.2735 | 6.30× |
| ties | 256 | 4 | skyline_minimax_rank | 1.4013 | 0.2107 | 6.65× |
| ties | 256 | 4 | skyline_leximin_rank | 1.3852 | 0.1763 | 7.86× |
| reverse chain | 512 | 14 | skyline | 3.1810 | 0.4962 | 6.41× |
| reverse chain | 512 | 14 | skyline_layers | 466.3884 | 0.7923 | 588.64× |
| reverse chain | 512 | 14 | skyline_minimax_rank | 15.5261 | 0.5993 | 25.91× |
| reverse chain | 512 | 14 | skyline_leximin_rank | 17.3873 | 0.9543 | 18.22× |
| random | 512 | 4 | skyline | 1.8132 | 1.0377 | 1.75× |
| random | 512 | 4 | skyline_layers | 6.8385 | 0.7984 | 8.57× |
| random | 512 | 4 | skyline_minimax_rank | 3.2163 | 0.8110 | 3.97× |
| random | 512 | 4 | skyline_leximin_rank | 2.4502 | 0.5955 | 4.11× |
| antichain | 512 | 2 | skyline | 2.8154 | 0.3705 | 7.60× |
| antichain | 512 | 2 | skyline_layers | 3.2968 | 0.4479 | 7.36× |
| antichain | 512 | 2 | skyline_minimax_rank | 2.7274 | 0.4252 | 6.41× |
| antichain | 512 | 2 | skyline_leximin_rank | 3.1554 | 0.4969 | 6.35× |
| wide 14D | 512 | 14 | skyline | 5.4714 | 1.9748 | 2.77× |
| wide 14D | 512 | 14 | skyline_layers | 8.0612 | 2.2361 | 3.60× |
| wide 14D | 512 | 14 | skyline_minimax_rank | 11.4622 | 1.5709 | 7.30× |
| wide 14D | 512 | 14 | skyline_leximin_rank | 11.1867 | 1.6582 | 6.75× |
| ties | 512 | 4 | skyline | 0.7563 | 0.3140 | 2.41× |
| ties | 512 | 4 | skyline_layers | 5.0280 | 0.6768 | 7.43× |
| ties | 512 | 4 | skyline_minimax_rank | 6.0759 | 0.4500 | 13.50× |
| ties | 512 | 4 | skyline_leximin_rank | 5.6851 | 0.4600 | 12.36× |
| reverse chain | 1024 | 14 | skyline | 15.1665 | 1.4423 | 10.52× |
| reverse chain | 1024 | 14 | skyline_layers | 4528.6778 | 3.9119 | 1157.66× |
| reverse chain | 1024 | 14 | skyline_minimax_rank | 56.4360 | 1.2647 | 44.62× |
| reverse chain | 1024 | 14 | skyline_leximin_rank | 49.1871 | 1.1560 | 42.55× |
| random | 1024 | 4 | skyline | 5.3024 | 1.6061 | 3.30× |
| random | 1024 | 4 | skyline_layers | 17.8054 | 3.0642 | 5.81× |
| random | 1024 | 4 | skyline_minimax_rank | 9.6049 | 1.1810 | 8.13× |
| random | 1024 | 4 | skyline_leximin_rank | 8.9266 | 0.9978 | 8.95× |
| antichain | 1024 | 2 | skyline | 6.9768 | 0.7098 | 9.83× |
| antichain | 1024 | 2 | skyline_layers | 10.9033 | 1.1537 | 9.45× |
| antichain | 1024 | 2 | skyline_minimax_rank | 11.4369 | 1.3926 | 8.21× |
| antichain | 1024 | 2 | skyline_leximin_rank | 10.2726 | 0.9618 | 10.68× |
| wide 14D | 1024 | 14 | skyline | 15.1742 | 4.6466 | 3.27× |
| wide 14D | 1024 | 14 | skyline_layers | 16.1632 | 4.9268 | 3.28× |
| wide 14D | 1024 | 14 | skyline_minimax_rank | 54.6965 | 6.2445 | 8.76× |
| wide 14D | 1024 | 14 | skyline_leximin_rank | 51.1443 | 5.2099 | 9.82× |
| ties | 1024 | 4 | skyline | 2.4160 | 0.6621 | 3.65× |
| ties | 1024 | 4 | skyline_layers | 16.0366 | 1.3288 | 12.07× |
| ties | 1024 | 4 | skyline_minimax_rank | 29.5161 | 1.2277 | 24.04× |
| ties | 1024 | 4 | skyline_leximin_rank | 22.7483 | 0.9749 | 23.33× |

## Larger matrices on the optimized build

The scaling check inserts shuffled integer IDs and sets both metrics equal
to the ID. Minimizing both yields a chain. Maximizing the second yields
an antichain. The harness checks every ID, layer and ordinal rank against
the closed-form answer for that distribution. Times below give median
milliseconds for five full fetches after one warmup. These runs measure
the optimized build alone and cover two criteria only.

| Rows | Data | Skyline | Layers | Minimax | Leximin |
|---:|---|---:|---:|---:|---:|
| 10000 | chain | 7.32 | 21.44 | 8.14 | 5.32 |
| 10000 | antichain | 10.17 | 18.09 | 23.97 | 15.69 |
| 100000 | chain | 154.37 | 400.49 | 282.45 | 281.04 |
| 100000 | antichain | 364.22 | 358.8 | 415.16 | 483.6 |

"""Compare two sqlite_skyline.so builds compiled with the same flags."""

import argparse
import platform
import random
import sqlite3
import statistics
import time
from contextlib import closing
from pathlib import Path

METHODS = ("skyline", "skyline_layers", "skyline_minimax_rank", "skyline_leximin_rank")


def datasets(n):
    rng = random.Random(1729)
    mixed = ("ASC", "DESC") * 2
    yield "reverse chain", ("ASC",) * 14, [(1,) * 13 + (n - i,) for i in range(n)]
    yield "random", mixed, [tuple(rng.random() for _ in mixed) for _ in range(n)]
    yield "antichain", mixed[:2], [(i, i) for i in range(n)]
    yield "wide 14D", ("ASC",) * 14, [(i,) + (0,) * 12 + (-i,) for i in range(n)]
    yield "ties", mixed, [tuple(rng.randrange(4) for _ in mixed) for _ in range(n)]


def prepare(db, rows, columns):
    db.execute("DROP TABLE IF EXISTS items")
    db.execute(f"CREATE TABLE items(id TEXT, {','.join(columns)})")
    marks = ",".join("?" for _ in columns)
    db.executemany(
        f"INSERT INTO items VALUES (?, {marks})",
        ((str(i), *row) for i, row in enumerate(rows)),
    )
    db.commit()


def compare(dbs, sql, reps):
    # Warm up both statements, then alternate which build runs first.
    expected = dbs[0].execute(sql).fetchall()
    if dbs[1].execute(sql).fetchall() != expected:
        raise RuntimeError(f"warmup results differ for {sql}")
    samples = ([], [])
    for run in range(reps):
        for i in (run % 2, 1 - run % 2):
            start = time.perf_counter_ns()
            result = dbs[i].execute(sql).fetchall()
            elapsed = time.perf_counter_ns() - start
            if result != expected:
                raise RuntimeError(f"timed results differ for {sql}")
            samples[i].append(elapsed / 1e6)
            del result
    return [statistics.median(times) for times in samples]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--sizes", nargs="+", type=int, default=[256, 512, 1024])
    parser.add_argument("--reps", type=int, default=5)
    args = parser.parse_args()
    if min(args.sizes) < 1 or args.reps < 1:
        parser.error("sizes and reps must be positive")

    with (
        closing(sqlite3.connect(":memory:")) as a,
        closing(sqlite3.connect(":memory:")) as b,
    ):
        for db, path in ((a, args.before), (b, args.after)):
            db.enable_load_extension(True)
            db.load_extension(str(path.resolve()))
            db.enable_load_extension(False)

        print(
            f"Python {platform.python_version()}, SQLite {sqlite3.sqlite_version}, "
            f"{platform.machine()}. Median of {args.reps} full query fetches per build "
            "after one warmup, excluding setup. Speedup = before / after.\n"
        )
        print(
            "| Data | Rows | Criteria | Method | Before (ms) | After (ms) | Speedup |"
        )
        print("|---|---:|---:|---|---:|---:|---:|")
        for size in args.sizes:
            for name, directions, rows in datasets(size):
                columns = [f"c{i}" for i in range(len(directions))]
                for db in (a, b):
                    prepare(db, rows, columns)
                terms = ",".join(f"'{c} {d}'" for c, d in zip(columns, directions))
                for method in METHODS:
                    sql = f"SELECT * FROM {method}('items','id',{terms})"
                    old, new = compare((a, b), sql, args.reps)
                    print(
                        f"| {name} | {size} | {len(columns)} | {method} | "
                        f"{old:.4f} | {new:.4f} | {old / new:.2f}× |",
                        flush=True,
                    )


if __name__ == "__main__":
    main()

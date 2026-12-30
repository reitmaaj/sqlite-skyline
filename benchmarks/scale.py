"""Check large two-criterion queries against closed-form expected results."""

import random
import sqlite3
import statistics
import sys
import time
from contextlib import closing
from pathlib import Path

from compare import METHODS


def expected_rows(n, order, method):
    # Both columns equal the ID. Minimizing both yields a chain, reversing
    # one direction makes every row nondominated with complementary ranks.
    if method == "skyline_layers":
        return [(k, k + 1 if order == "ASC" else 1) for k in range(n)]
    if method == "skyline":
        return [(k,) for k in range(n if order == "DESC" else 1)]
    if order == "ASC":
        return [(0, 1)]
    by_worst = sorted(range(n), key=lambda k: (max(k, n - 1 - k), k))
    return [(k, i + 1) for i, k in enumerate(by_worst)]


def run(db, n):
    ids = list(range(n))
    random.Random(1729).shuffle(ids)
    db.execute("DELETE FROM items")
    db.executemany("INSERT INTO items VALUES(?,?,?)", ((i, i, i) for i in ids))
    db.commit()
    for order in ("ASC", "DESC"):
        for method in METHODS:
            sql = f"SELECT * FROM {method}('items','id','x ASC','y {order}')"
            expected = expected_rows(n, order, method)
            samples = []
            for _ in range(6):
                start = time.perf_counter_ns()
                result = db.execute(sql).fetchall()
                samples.append((time.perf_counter_ns() - start) / 1e6)
                if result != expected:
                    raise RuntimeError(f"incorrect result at n={n} for {sql}")
                del result
            print(
                n, order, method, round(statistics.median(samples[1:]), 2), flush=True
            )


if __name__ == "__main__":
    with closing(sqlite3.connect(":memory:")) as connection:
        connection.enable_load_extension(True)
        connection.load_extension(str(Path(sys.argv[1]).resolve()))
        connection.enable_load_extension(False)
        connection.execute("CREATE TABLE items(id,x,y)")
        for size in (10_000, 100_000):
            run(connection, size)

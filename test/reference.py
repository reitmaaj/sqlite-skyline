"""Compare complete SQL result sequences with a small independent oracle."""

import random
import sqlite3
import sys
from contextlib import closing
from pathlib import Path


def reference(rows, signs):
    # Normalize to minimization and peel a graph of strict dominators.
    points = {
        key: tuple(s * float(v) for s, v in zip(signs, values)) for key, *values in rows
    }
    parents = {
        key: {
            other
            for other, q in points.items()
            if q != p and all(a <= b for a, b in zip(q, p))
        }
        for key, p in points.items()
    }
    layers = []
    remaining = set(points)
    depth = 1
    while remaining:
        front = {k for k in remaining if parents[k].isdisjoint(remaining)}
        layers.extend((k, depth) for k in sorted(front))
        remaining -= front
        depth += 1

    # Dense ranks count distinct better values, including dominated rows.
    skyline = [k for k, level in layers if level == 1]
    columns = [set(column) for column in zip(*points.values())]
    profiles = {}
    for k in skyline:
        ranks = [1 + sum(v < x for v in col) for x, col in zip(points[k], columns)]
        profiles[k] = sorted(ranks, reverse=True)

    def ranked(score):
        order = sorted(skyline, key=lambda k: (score(profiles[k]), k))
        return [(k, pos) for pos, k in enumerate(order, 1)]

    return {
        "skyline": [(k,) for k in skyline],
        "skyline_layers": layers,
        "skyline_minimax_rank": ranked(max),
        "skyline_leximin_rank": ranked(tuple),
    }


def matrices():
    yield [], (1,)
    yield [(1, 0.0)], (-1,)
    yield [(k, 0, -0.0) for k in (2**63 - 1, 0, -(2**63))], (1, -1)
    yield [(k, 0.5) for k in ("Å", "Ω", "", "a", "aa", "A")], (1,)
    # Same worst ranks, distinct rank profiles. Dominated rows affect ranks.
    yield [(1, 0, 1, 2), (2, 2, 0, 0), (3, 1, 1, 2), (4, 2, 0, 1)], (1, 1, 1)
    for n in (31, 32, 33, 65, 129, 257):
        rows = [(i, i, i) for i in reversed(range(n))]
        yield rows, (1, 1)  # chain
        yield rows, (1, -1)  # antichain

    rng = random.Random(20261231)
    for case in range(250):
        signs = [rng.choice((-1, 1)) for _ in range(rng.choice((1, 2, 3, 5, 14)))]
        rows = []
        for i in range(rng.randint(1, 40)):
            key = i - 20 if case % 2 else f"α{i}"
            rows.append((key, *(rng.choice((-1, -0.5, 0, 0.5, 1)) for _ in signs)))
        rng.shuffle(rows)
        yield rows, signs
        yield rows[::-1], signs


def query(db, method, signs):
    args = [f"c{i} {'ASC' if s == 1 else 'DESC'}" for i, s in enumerate(signs)]
    sql = f"SELECT * FROM {method}('items','id',{','.join('?' for _ in args)})"
    return db.execute(sql, args).fetchall()


def load(db, rows):
    db.execute("DELETE FROM items")
    db.executemany(
        "INSERT INTO items VALUES(" + ",".join(["?"] * 16) + ")",
        (tuple(row) + (0,) * (16 - len(row)) for row in rows),
    )


def check(db):
    db.execute("CREATE TABLE items(id," + ",".join(f"c{i}" for i in range(15)) + ")")
    for number, (rows, signs) in enumerate(matrices(), 1):
        load(db, rows)
        for method, expected in reference(rows, signs).items():
            actual = query(db, method, signs)
            if actual != expected:
                raise AssertionError((number, method, signs, rows, expected, actual))

    for ids, dims, error in [
        (list(range(257)) + [0], 1, "duplicate id"),
        (["α", "a", "α", None], 1, "duplicate id"),
        ([1, "1"], 1, "mixed id"),
        ([1], 15, "too many criteria"),
    ]:
        load(db, [(k,) for k in ids])
        for method in reference([], (1,)):
            try:
                query(db, method, [1] * dims)
            except sqlite3.Error as exc:
                if error not in str(exc):
                    raise
            else:
                raise AssertionError((method, error))
    print(f"Passed {number} matrices and 4 rejection cases across all four methods")


if __name__ == "__main__":
    with closing(sqlite3.connect(":memory:")) as connection:
        connection.enable_load_extension(True)
        connection.load_extension(str(Path(sys.argv[1]).resolve()))
        connection.enable_load_extension(False)
        check(connection)

#!/bin/sh -eu

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE t(id INTEGER PRIMARY KEY, c1 REAL, c2 REAL);
INSERT INTO t VALUES
    (1, 1, 1),
    (2, 2, 2),
    (3, 3, 3);

SELECT group_concat(id || ':' || rank, ',')
FROM skyline_minimax_rank('t', 'id', 'c1 ASC', 'c2 ASC');
SQL
)"

# only id=1 is skyline, but its ranks are computed against all rows first.
expected="1:1"

if [ "$out" != "$expected" ]; then
    echo "unexpected rank-domain vs skyline-domain behavior"
    echo "got:"
    printf '%s\n' "$out"
    echo "expected:"
    printf '%s\n' "$expected"
    exit 1
fi

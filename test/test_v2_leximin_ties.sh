#!/bin/sh -eu

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE t(id INTEGER PRIMARY KEY, c1 REAL, c2 REAL, c3 REAL);
INSERT INTO t VALUES
    (1, 1, 4, 2),
    (2, 2, 3, 4),
    (3, 3, 2, 1),
    (4, 4, 1, 3);

SELECT group_concat(id || ':' || rank, ',')
FROM skyline_leximin_rank('t', 'id', 'c1 ASC', 'c2 ASC', 'c3 ASC');
SQL
)"

# all rows are skyline; leximin profiles are internally compared ascending,
# yielding order 3,1,4,2 on this fixture.
expected="3:1,1:2,4:3,2:4"

if [ "$out" != "$expected" ]; then
    echo "unexpected leximin tie/profile ordering"
    echo "got:"
    printf '%s\n' "$out"
    echo "expected:"
    printf '%s\n' "$expected"
    exit 1
fi

#!/bin/sh -eu

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE t(id INTEGER PRIMARY KEY, c1 REAL, c2 REAL);
INSERT INTO t VALUES
    (1, 1, 7),
    (2, 2, 9),
    (3, 3, 11),
    (4, 4, 13);

SELECT group_concat(id || ':' || rank, ',')
FROM skyline_minimax_rank('t', 'id', 'c1 ASC', 'c2 DESC');
SQL
)"

# all rows are skyline (strict tradeoff). worst_rank ties occur:
# id2 and id3 both have worst_rank=3 and must be id-ordered.
expected="2:1,3:2,1:3,4:4"

if [ "$out" != "$expected" ]; then
    echo "unexpected minimax tie ordering"
    echo "got:"
    printf '%s\n' "$out"
    echo "expected:"
    printf '%s\n' "$expected"
    exit 1
fi

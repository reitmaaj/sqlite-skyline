#!/bin/sh -eu

. ./test/lib.sh

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE t(id TEXT, c1 REAL, c2 REAL);
INSERT INTO t VALUES
    ('a', 1, 7),
    ('b', 2, 9),
    ('c', 3, 11),
    ('d', 4, 13);

SELECT group_concat(id || ':' || rank, ',')
FROM skyline_minimax_rank('t', 'id', 'c1 ASC', 'c2 DESC');
SQL
)"

# all rows skyline (strict tradeoff); b and c tie on worst-rank and break by id ASC.
expect_eq "$out" "b:1,c:2,a:3,d:4" "text id deterministic tie-break"

#!/bin/sh -eu

. ./test/lib.sh

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE t(id INTEGER PRIMARY KEY, c1 REAL, c2 REAL);
INSERT INTO t VALUES (1,1,7),(2,2,9),(3,3,11),(4,4,13);

SELECT group_concat(rank, ',')
FROM skyline_minimax_rank('t', 'id', 'c1 ASC', 'c2 DESC');

SELECT group_concat(rank, ',')
FROM skyline_leximin_rank('t', 'id', 'c1 ASC', 'c2 DESC');
SQL
)"

expect_eq "$out" "1,2,3,4
1,2,3,4" "v2 rank contiguity"

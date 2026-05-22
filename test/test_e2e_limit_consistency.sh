#!/bin/sh -eu

. ./test/lib.sh

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE items(id INTEGER PRIMARY KEY, cost REAL, value REAL, risk REAL);
INSERT INTO items VALUES
    (1, 1, 10, 2),
    (2, 3, 8, 4),
    (3, 8, 7, 1),
    (4, 4, 6, 3),
    (5, 10, 2, 8);

SELECT id FROM skyline_minimax_rank('items', 'id', 'cost ASC', 'value DESC', 'risk ASC') LIMIT 1;
SELECT id FROM skyline_leximin_rank('items', 'id', 'cost ASC', 'value DESC', 'risk ASC') LIMIT 1;
SQL
)"

expect_eq "$out" "1
1" "LIMIT 1 winner consistency for fixture"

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

SELECT group_concat(i.id, ',')
FROM items i
JOIN skyline('items', 'id', 'cost ASC', 'value DESC', 'risk ASC') s USING (id);

SELECT group_concat(i.id || ':' || r.rank, ',')
FROM items i
JOIN skyline_leximin_rank('items', 'id', 'cost ASC', 'value DESC', 'risk ASC') r USING (id);
SQL
)"

expect_eq "$out" "1,3
1:1,3:2" "e2e join composition shapes"

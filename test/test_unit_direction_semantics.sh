#!/bin/sh -eu

. ./test/lib.sh

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE items(id INTEGER PRIMARY KEY, cost REAL, value REAL);
INSERT INTO items VALUES
  (1, 1, 10),
  (2, 2, 9),
  (3, 3, 8),
  (4, 4, 7);

SELECT group_concat(id, ',')
FROM skyline('items', 'id', 'cost ASC', 'value ASC');

SELECT group_concat(id, ',')
FROM skyline('items', 'id', 'cost ASC', 'value DESC');
SQL
)"

# ASC/ASC: strict tradeoff (cost low vs value low) keeps all rows non-dominated.
# ASC/DESC: id=1 dominates all others.
expect_eq "$out" "1,2,3,4
1" "direction semantics across ASC/DESC"

#!/bin/sh -eu

. ./test/lib.sh

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE items(id TEXT, cost REAL, value REAL);
INSERT INTO items VALUES
  ('b', 1, 4),
  ('a', 2, 3),
  ('d', 3, 2),
  ('c', 4, 1),
  ('e', 5, 0);

SELECT group_concat(id || ':' || layer, ',')
FROM skyline_layers('items', 'id', 'cost ASC', 'value ASC');
SQL
)"

# all rows are skyline for strict tradeoff cost ASC/value ASC; deterministic id order at same layer.
expect_eq "$out" "a:1,b:1,c:1,d:1,e:1" "layers ordering with TEXT ids"

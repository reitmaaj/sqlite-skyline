#!/bin/sh -eu

. ./test/lib.sh

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE t(id INTEGER PRIMARY KEY, cost REAL, value REAL);
INSERT INTO t VALUES (1, 1, 2), (2, 2, 1);

SELECT group_concat(id, ',')
FROM skyline('t', 'id', 'cost desc');

SELECT group_concat(id, ',')
FROM skyline('t', 'id', '  cost   ASC   ');

SELECT group_concat(id, ',')
FROM skyline('t', 'id', '"cost" DESC');
SQL
)"

expect_eq "$out" "2
1
2" "parser accepts lowercase/whitespace/quoted identifier"

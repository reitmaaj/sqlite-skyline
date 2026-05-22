#!/bin/sh -eu

. ./test/lib.sh

out_empty="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE e(id INTEGER PRIMARY KEY, cost REAL, value REAL);
SELECT count(*) FROM skyline('e', 'id', 'cost ASC');
SELECT count(*) FROM skyline_layers('e', 'id', 'cost ASC');
SELECT count(*) FROM skyline_minimax_rank('e', 'id', 'cost ASC');
SELECT count(*) FROM skyline_leximin_rank('e', 'id', 'cost ASC');
SQL
)"
expect_eq "$out_empty" "0
0
0
0" "empty tables yield empty outputs"

out_single="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE s(id INTEGER PRIMARY KEY, cost REAL, value REAL);
INSERT INTO s VALUES (7, 10, 20);
SELECT group_concat(id, ',') FROM skyline('s', 'id', 'cost ASC', 'value DESC');
SELECT group_concat(id || ':' || layer, ',') FROM skyline_layers('s', 'id', 'cost ASC', 'value DESC');
SELECT group_concat(id || ':' || rank, ',') FROM skyline_minimax_rank('s', 'id', 'cost ASC', 'value DESC');
SELECT group_concat(id || ':' || rank, ',') FROM skyline_leximin_rank('s', 'id', 'cost ASC', 'value DESC');
SQL
)"
expect_eq "$out_single" "7
7:1
7:1
7:1" "single-row behavior"

#!/bin/sh -eu

. ./test/lib.sh

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
SELECT group_concat(name, ',') FROM pragma_table_info('skyline');
SELECT group_concat(name, ',') FROM pragma_table_info('skyline_layers');
SELECT group_concat(name, ',') FROM pragma_table_info('skyline_minimax_rank');
SELECT group_concat(name, ',') FROM pragma_table_info('skyline_leximin_rank');
SQL
)"

expect_eq "$out" "id
id,layer
id,rank
id,rank" "visible schema contracts"

#!/bin/sh -eu

. ./test/lib.sh

tmp_dir="$(mk_tmp_dir)"
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM

cat >"$tmp_dir/minimax_bad_args.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE x(id INTEGER, cost REAL);
INSERT INTO x VALUES (1, 1);
SELECT * FROM skyline_minimax_rank(123, 'id', 'cost ASC');
SQL
expect_fail_contains "table name and id column must be TEXT" "$tmp_dir/minimax_bad_args.sql" "$tmp_dir/minimax_bad_args.out"

cat >"$tmp_dir/leximin_bad_args.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE x(id INTEGER, cost REAL);
INSERT INTO x VALUES (1, 1);
SELECT * FROM skyline_leximin_rank('x', 456, 'cost ASC');
SQL
expect_fail_contains "table name and id column must be TEXT" "$tmp_dir/leximin_bad_args.sql" "$tmp_dir/leximin_bad_args.out"

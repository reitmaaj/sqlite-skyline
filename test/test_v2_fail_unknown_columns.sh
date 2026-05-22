#!/bin/sh -eu

. ./test/lib.sh

tmp_dir="$(mk_tmp_dir)"
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM

cat >"$tmp_dir/minimax_bad_col.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE x(id INTEGER, cost REAL);
INSERT INTO x VALUES (1, 1);
SELECT * FROM skyline_minimax_rank('x', 'id', 'missing_col ASC');
SQL
expect_fail_contains "no such column: \"missing_col\"" "$tmp_dir/minimax_bad_col.sql" "$tmp_dir/minimax_bad_col.out"

cat >"$tmp_dir/leximin_bad_col.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE x(id INTEGER, cost REAL);
INSERT INTO x VALUES (1, 1);
SELECT * FROM skyline_leximin_rank('x', 'id', 'missing_col ASC');
SQL
expect_fail_contains "no such column: \"missing_col\"" "$tmp_dir/leximin_bad_col.sql" "$tmp_dir/leximin_bad_col.out"

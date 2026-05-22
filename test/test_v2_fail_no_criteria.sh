#!/bin/sh -eu

. ./test/lib.sh

tmp_dir="$(mk_tmp_dir)"
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM

cat >"$tmp_dir/minimax.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE a(id INTEGER, cost REAL);
INSERT INTO a VALUES (1, 1);
SELECT * FROM skyline_minimax_rank('a', 'id');
SQL
expect_fail_contains "no query solution" "$tmp_dir/minimax.sql" "$tmp_dir/minimax.out"

cat >"$tmp_dir/leximin.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE a(id INTEGER, cost REAL);
INSERT INTO a VALUES (1, 1);
SELECT * FROM skyline_leximin_rank('a', 'id');
SQL
expect_fail_contains "no query solution" "$tmp_dir/leximin.sql" "$tmp_dir/leximin.out"

#!/bin/sh -eu

. ./test/lib.sh

tmp_dir="$(mk_tmp_dir)"
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM

cat >"$tmp_dir/minimax_bad.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE a(id INTEGER, cost REAL);
INSERT INTO a VALUES (1, 1);
SELECT * FROM skyline_minimax_rank('a', 'id', 'cost ASC DESC');
SQL
expect_fail_contains "trailing tokens in criterion 'cost ASC DESC'" "$tmp_dir/minimax_bad.sql" "$tmp_dir/minimax_bad.out"

cat >"$tmp_dir/leximin_bad.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE a(id INTEGER, cost REAL);
INSERT INTO a VALUES (1, 1);
SELECT * FROM skyline_leximin_rank('a', 'id', 'cost ASC DESC');
SQL
expect_fail_contains "trailing tokens in criterion 'cost ASC DESC'" "$tmp_dir/leximin_bad.sql" "$tmp_dir/leximin_bad.out"

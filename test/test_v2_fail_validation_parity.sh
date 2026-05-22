#!/bin/sh -eu

. ./test/lib.sh

tmp_dir="$(mk_tmp_dir)"
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM

cat >"$tmp_dir/dup_minimax.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE d(id INTEGER, cost REAL, value REAL);
INSERT INTO d VALUES (1, 1, 1), (1, 2, 2);
SELECT * FROM skyline_minimax_rank('d', 'id', 'cost ASC');
SQL
expect_fail_contains "duplicate id encountered" "$tmp_dir/dup_minimax.sql" "$tmp_dir/dup_minimax.out"

cat >"$tmp_dir/mixed_leximin.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE m(id, cost REAL, value REAL);
INSERT INTO m VALUES (1, 1, 1), ('2', 2, 2);
SELECT * FROM skyline_leximin_rank('m', 'id', 'cost ASC');
SQL
expect_fail_contains "mixed id storage classes are not allowed" "$tmp_dir/mixed_leximin.sql" "$tmp_dir/mixed_leximin.out"

cat >"$tmp_dir/null_crit.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE n(id INTEGER, cost REAL);
INSERT INTO n VALUES (1, NULL);
SELECT * FROM skyline_minimax_rank('n', 'id', 'cost ASC');
SQL
expect_fail_contains "criterion value must not be NULL: cost" "$tmp_dir/null_crit.sql" "$tmp_dir/null_crit.out"

cat >"$tmp_dir/text_crit.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE t(id INTEGER, cost TEXT);
INSERT INTO t VALUES (1, '3.14');
SELECT * FROM skyline_leximin_rank('t', 'id', 'cost ASC');
SQL
expect_fail_contains "criterion value must be INTEGER or REAL: cost" "$tmp_dir/text_crit.sql" "$tmp_dir/text_crit.out"

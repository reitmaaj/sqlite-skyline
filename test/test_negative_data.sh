#!/bin/sh -eu

. ./test/lib.sh

tmp_dir="$(mk_tmp_dir)"
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM

cat >"$tmp_dir/dup.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE d(id INTEGER, cost REAL, value REAL);
INSERT INTO d VALUES (1, 1, 1), (1, 2, 2);
SELECT * FROM skyline('d', 'id', 'cost ASC');
SQL
expect_fail_contains "duplicate id encountered" "$tmp_dir/dup.sql" "$tmp_dir/dup.out"

cat >"$tmp_dir/mixed.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE m(id, cost REAL, value REAL);
INSERT INTO m VALUES (1, 1, 1), ('2', 2, 2);
SELECT * FROM skyline('m', 'id', 'cost ASC');
SQL
expect_fail_contains "mixed id storage classes are not allowed" "$tmp_dir/mixed.sql" "$tmp_dir/mixed.out"

cat >"$tmp_dir/real_id.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE r(id REAL, cost REAL, value REAL);
INSERT INTO r VALUES (1.5, 1, 1);
SELECT * FROM skyline('r', 'id', 'cost ASC');
SQL
expect_fail_contains "id must be INTEGER or TEXT" "$tmp_dir/real_id.sql" "$tmp_dir/real_id.out"

cat >"$tmp_dir/non_numeric.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE t(id INTEGER, cost TEXT, value REAL);
INSERT INTO t VALUES (1, '3.14', 1);
SELECT * FROM skyline('t', 'id', 'cost ASC');
SQL
expect_fail_contains "criterion value must be INTEGER or REAL: cost" "$tmp_dir/non_numeric.sql" "$tmp_dir/non_numeric.out"

cat >"$tmp_dir/null_criterion.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE n(id INTEGER, cost REAL, value REAL);
INSERT INTO n VALUES (1, NULL, 1);
SELECT * FROM skyline('n', 'id', 'cost ASC');
SQL
expect_fail_contains "criterion value must not be NULL: cost" "$tmp_dir/null_criterion.sql" "$tmp_dir/null_criterion.out"

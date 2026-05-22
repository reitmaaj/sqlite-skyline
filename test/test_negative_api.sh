#!/bin/sh -eu

. ./test/lib.sh

tmp_dir="$(mk_tmp_dir)"
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM

cat >"$tmp_dir/no_criteria.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE a(id INTEGER, cost REAL);
INSERT INTO a VALUES (1, 1);
SELECT * FROM skyline('a', 'id');
SQL
expect_fail_contains "no query solution" "$tmp_dir/no_criteria.sql" "$tmp_dir/no_criteria.out"

cat >"$tmp_dir/invalid_criterion.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE a(id INTEGER, cost REAL);
INSERT INTO a VALUES (1, 1);
SELECT * FROM skyline('a', 'id', 'cost ASC DESC');
SQL
expect_fail_contains "trailing tokens in criterion 'cost ASC DESC'" "$tmp_dir/invalid_criterion.sql" "$tmp_dir/invalid_criterion.out"

cat >"$tmp_dir/non_contiguous.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE a(id INTEGER, cost REAL, value REAL);
INSERT INTO a VALUES (1, 1, 1);
SELECT * FROM skyline WHERE table_name='a' AND id_column='id' AND c2='value DESC';
SQL
expect_fail_contains "no query solution" "$tmp_dir/non_contiguous.sql" "$tmp_dir/non_contiguous.out"

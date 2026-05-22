#!/bin/sh -eu

. ./test/lib.sh

tmp_dir="$(mk_tmp_dir)"
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM

cat >"$tmp_dir/layers_dup.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE d(id INTEGER, cost REAL);
INSERT INTO d VALUES (1, 1), (1, 2);
SELECT * FROM skyline_layers('d', 'id', 'cost ASC');
SQL
expect_fail_contains "duplicate id encountered" "$tmp_dir/layers_dup.sql" "$tmp_dir/layers_dup.out"

cat >"$tmp_dir/layers_mixed.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE m(id, cost REAL);
INSERT INTO m VALUES (1, 1), ('2', 2);
SELECT * FROM skyline_layers('m', 'id', 'cost ASC');
SQL
expect_fail_contains "mixed id storage classes are not allowed" "$tmp_dir/layers_mixed.sql" "$tmp_dir/layers_mixed.out"

cat >"$tmp_dir/layers_text_crit.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE t(id INTEGER, cost TEXT);
INSERT INTO t VALUES (1, '3.14');
SELECT * FROM skyline_layers('t', 'id', 'cost ASC');
SQL
expect_fail_contains "criterion value must be INTEGER or REAL: cost" "$tmp_dir/layers_text_crit.sql" "$tmp_dir/layers_text_crit.out"

#!/bin/sh -eu

. ./test/lib.sh

tmp_dir="$(mk_tmp_dir)"
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM

cat >"$tmp_dir/badshape.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE t(id INTEGER PRIMARY KEY, cost REAL);
INSERT INTO t VALUES (1, 1);
SELECT * FROM skyline WHERE c1='cost ASC';
SQL

expect_fail_contains "no query solution" "$tmp_dir/badshape.sql" "$tmp_dir/badshape.out"

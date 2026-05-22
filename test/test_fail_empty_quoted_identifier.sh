#!/bin/sh -eu

. ./test/lib.sh

tmp_dir="$(mk_tmp_dir)"
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM

cat >"$tmp_dir/empty_qid.sql" <<'SQL'
.load ./sqlite_skyline
CREATE TABLE t(id INTEGER, cost REAL);
INSERT INTO t VALUES (1, 1);
SELECT * FROM skyline('t', 'id', '"" ASC');
SQL

expect_fail_contains "no such column: \"\"" "$tmp_dir/empty_qid.sql" "$tmp_dir/out.txt"

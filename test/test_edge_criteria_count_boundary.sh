#!/bin/sh -eu

. ./test/lib.sh

tmp_dir="$(mk_tmp_dir)"
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM

# Build table and valid 14-criteria call (same column repeated).
{
    echo ".load ./sqlite_skyline"
    echo "CREATE TABLE t(id INTEGER PRIMARY KEY, c REAL);"
    echo "INSERT INTO t VALUES (1, 1), (2, 2);"
    printf "SELECT count(*) FROM skyline('t', 'id'"
    i=1
    while [ "$i" -le 14 ]; do
        printf ", 'c ASC'"
        i=$((i + 1))
    done
    echo ");"
} >"$tmp_dir/ok14.sql"

out14="$(sqlite3 :memory: <"$tmp_dir/ok14.sql")"
expect_eq "$out14" "1" "14 criteria accepted"

# Build 15-criteria call, must fail explicitly.
{
    echo ".load ./sqlite_skyline"
    echo "CREATE TABLE t(id INTEGER PRIMARY KEY, c REAL);"
    echo "INSERT INTO t VALUES (1, 1), (2, 2);"
    printf "SELECT * FROM skyline('t', 'id'"
    i=1
    while [ "$i" -le 15 ]; do
        printf ", 'c ASC'"
        i=$((i + 1))
    done
    echo ");"
} >"$tmp_dir/fail15.sql"

expect_fail_contains "too many criteria for SQLite virtual-table argument passing" "$tmp_dir/fail15.sql" "$tmp_dir/fail15.out"

# Build 65-criteria call, must fail (SQLite parser/vtab path).
{
    echo ".load ./sqlite_skyline"
    echo "CREATE TABLE t(id INTEGER PRIMARY KEY, c REAL);"
    echo "INSERT INTO t VALUES (1, 1), (2, 2);"
    printf "SELECT * FROM skyline('t', 'id'"
    i=1
    while [ "$i" -le 65 ]; do
        printf ", 'c ASC'"
        i=$((i + 1))
    done
    echo ");"
} >"$tmp_dir/fail65.sql"

expect_fail_contains "too many arguments on skyline()" "$tmp_dir/fail65.sql" "$tmp_dir/fail65.out"

#!/bin/sh -eu

expect_eq() {
    got="$1"
    expected="$2"
    label="$3"

    if [ "$got" != "$expected" ]; then
        echo "assertion failed: $label"
        echo "got:"
        printf '%s\n' "$got"
        echo "expected:"
        printf '%s\n' "$expected"
        exit 1
    fi
}

expect_fail_contains() {
    expected="$1"
    sql_file="$2"
    out_file="$3"

    if sqlite3 :memory: <"$sql_file" >"$out_file" 2>&1; then
        echo "expected query to fail"
        cat "$out_file"
        exit 1
    fi

    if ! grep -F "$expected" "$out_file" >/dev/null 2>&1; then
        echo "expected error substring not found"
        echo "expected: $expected"
        echo "got:"
        cat "$out_file"
        exit 1
    fi
}

mk_tmp_dir() {
    mktemp -d
}

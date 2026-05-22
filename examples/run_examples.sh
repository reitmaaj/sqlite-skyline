#!/bin/sh -eu

for sql in examples/*.sql; do
    echo "==> running $sql"
    sqlite3 :memory: <"$sql"
    echo
done

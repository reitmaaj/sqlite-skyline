#!/bin/sh -eu

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE items(id INTEGER PRIMARY KEY, cost REAL, value REAL);
INSERT INTO items(id, cost, value) VALUES
    (1, 10, 4),
    (2, 8, 3),
    (3, 9, 7),
    (4, 7, 2);

SELECT group_concat(id || ':' || rank, ',')
FROM skyline_minimax_rank('items', 'id', 'cost ASC', 'value DESC');
SQL
)"

expected="2:1,3:2,4:3"

if [ "$out" != "$expected" ]; then
    echo "unexpected minimax rank output"
    echo "got:"
    printf '%s\n' "$out"
    echo "expected:"
    printf '%s\n' "$expected"
    exit 1
fi

# strict schema: id, rank only
schema="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE items(id INTEGER PRIMARY KEY, cost REAL, value REAL);
INSERT INTO items(id, cost, value) VALUES (1, 1, 1);
SELECT group_concat(name, ',')
FROM pragma_table_info('skyline_minimax_rank')
;
SQL
)"

if [ "$schema" != "id,rank" ]; then
    echo "unexpected minimax virtual table schema"
    echo "got: $schema"
    exit 1
fi

#!/bin/sh -eu

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE items(id INTEGER PRIMARY KEY, cost REAL, value REAL, risk REAL);
INSERT INTO items(id, cost, value, risk) VALUES
    (1, 1, 10, 2),
    (2, 3, 8, 4),
    (3, 8, 7, 1),
    (4, 4, 6, 3),
    (5, 10, 2, 8);

SELECT group_concat(id || ':' || rank, ',')
FROM skyline_leximin_rank('items', 'id', 'cost ASC', 'value DESC', 'risk ASC');
SQL
)"

# Skyline rows are ids 1 and 3 for this dataset; leximin order is 1 then 3.
expected="1:1,3:2"

if [ "$out" != "$expected" ]; then
    echo "unexpected leximin rank output"
    echo "got:"
    printf '%s\n' "$out"
    echo "expected:"
    printf '%s\n' "$expected"
    exit 1
fi

# LIMIT 1 should return robust winner.
winner="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE items(id INTEGER PRIMARY KEY, cost REAL, value REAL, risk REAL);
INSERT INTO items(id, cost, value, risk) VALUES
    (1, 1, 10, 2),
    (2, 3, 8, 4),
    (3, 8, 7, 1),
    (4, 4, 6, 3),
    (5, 10, 2, 8);

SELECT id
FROM skyline_leximin_rank('items', 'id', 'cost ASC', 'value DESC', 'risk ASC')
LIMIT 1;
SQL
)"

if [ "$winner" != "1" ]; then
    echo "unexpected leximin winner"
    echo "got: $winner"
    exit 1
fi

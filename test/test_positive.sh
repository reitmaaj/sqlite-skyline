#!/bin/sh -eu

out="$(sqlite3 :memory: <<'SQL'
.load ./sqlite_skyline
CREATE TABLE items(id INTEGER PRIMARY KEY, cost REAL, value REAL);
INSERT INTO items(id, cost, value) VALUES
    (1, 10, 4),
    (2, 8, 3),
    (3, 9, 7),
    (4, 7, 2);

SELECT group_concat(id, ',') FROM skyline('items', 'id', 'cost ASC', 'value DESC');
SELECT group_concat(id || ':' || layer, ',') FROM skyline_layers('items', 'id', 'cost ASC', 'value DESC');
SQL
)"

expected="2,3,4
2:1,3:1,4:1,1:2"

if [ "$out" != "$expected" ]; then
    echo "unexpected skyline output"
    echo "got:"
    printf '%s\n' "$out"
    echo "expected:"
    printf '%s\n' "$expected"
    exit 1
fi

.load ./sqlite_skyline
.headers on
.mode column

CREATE TABLE items(
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL,
    cost REAL NOT NULL,
    value REAL NOT NULL
);

INSERT INTO items(id, name, cost, value) VALUES
    (1, 'alpha', 10, 4),
    (2, 'beta', 8, 3),
    (3, 'gamma', 9, 7),
    (4, 'delta', 7, 2);

-- Join skyline ids back to full rows
SELECT i.*
FROM items AS i
JOIN skyline('items', 'id', 'cost ASC', 'value DESC') AS s USING (id);

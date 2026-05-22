.load ./sqlite_skyline
.headers on
.mode column

CREATE TABLE items(id INTEGER PRIMARY KEY, cost REAL, value REAL);
INSERT INTO items(id, cost, value) VALUES
    (1, 10, 4),
    (2, 8, 3),
    (3, 9, 7),
    (4, 7, 2);

-- Pareto-optimal ids for cost ASC, value DESC
SELECT *
FROM skyline('items', 'id', 'cost ASC', 'value DESC');

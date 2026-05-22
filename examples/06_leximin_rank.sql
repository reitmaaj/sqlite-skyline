.load ./sqlite_skyline
.headers on
.mode column

CREATE TABLE items(id INTEGER PRIMARY KEY, cost REAL, value REAL, risk REAL);
INSERT INTO items(id, cost, value, risk) VALUES
    (1, 1, 10, 2),
    (2, 3, 8, 4),
    (3, 8, 7, 1),
    (4, 4, 6, 3),
    (5, 10, 2, 8);

SELECT *
FROM skyline_leximin_rank('items', 'id', 'cost ASC', 'value DESC', 'risk ASC');

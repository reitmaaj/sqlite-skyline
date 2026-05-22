.load ./sqlite_skyline
.headers on
.mode column

CREATE TABLE catalog(
    id INTEGER PRIMARY KEY,
    "unit cost" REAL NOT NULL,
    quality REAL NOT NULL
);

INSERT INTO catalog(id, "unit cost", quality) VALUES
    (1, 5.0, 7.0),
    (2, 4.5, 6.2),
    (3, 5.2, 8.1);

-- Double-quoted criterion identifier
SELECT *
FROM skyline('catalog', 'id', '"unit cost" ASC', 'quality DESC');

# sqlite-skyline

`sqlite-skyline` is a strict/plain C89 SQLite loadable extension for skyline queries.

## v1 API

```sql
SELECT *
FROM skyline('items', 'id', 'cost ASC', 'value DESC');

SELECT *
FROM skyline_layers('items', 'id', 'cost ASC', 'value DESC');
```

Both entry points are table-valued and intended for composition via joins:

```sql
SELECT i.*
FROM items i
JOIN skyline('items', 'id', 'cost ASC', 'value DESC') s USING (id);
```

## Criterion grammar (one string per criterion)

```text
criterion      := identifier direction?
identifier     := bare_identifier | double_quoted_identifier
direction      := ASC | DESC
```

Direction defaults to `ASC`.

Examples:

- `cost ASC`
- `value DESC`
- `"unit cost" ASC`

## Output schema

- `skyline(...)` returns: `id`
- `skyline_layers(...)` returns: `id, layer`

Deterministic ordering in v1:

- `skyline`: `id ASC`
- `skyline_layers`: `layer ASC, id ASC`

## v2 API (ordinal robust ranking)

```sql
SELECT *
FROM skyline_minimax_rank('items', 'id', 'cost ASC', 'value DESC');

SELECT *
FROM skyline_leximin_rank('items', 'id', 'cost ASC', 'value DESC', 'risk ASC');
```

Both return exactly:

- `id`
- `rank`

Where `rank` is ordinal `1..N` in each function's deterministic order.

Semantics:

- Dense ranks are computed per criterion over **all input rows**.
- Output rows are restricted to skyline rows.
- `skyline_minimax_rank` uses internal ordering by worst dense rank ascending, then `id ASC`.
- `skyline_leximin_rank` uses internal lexicographic ordering of descending dense-rank profiles, then `id ASC`.
- Internal diagnostics (score/profile/per-criterion ranks) are not exposed in v2.

## v1 validation rules (strict)

- Must provide at least one criterion.
- Each call accepts up to 14 criteria. The virtual table declares 64 hidden
  criterion columns for compatibility, but the filter rejects more than 14.
- `id` must be non-NULL.
- `id` type must be `INTEGER` or `TEXT`.
- All ids in one call must share one runtime storage class.
- Duplicate ids are rejected (fail-fast).
- Criteria values must be non-NULL and numeric storage classes only (`INTEGER`/`REAL`).
- Numeric-looking `TEXT` criteria values are rejected.

Unsupported cases fail loudly with SQLite errors.

## Performance

The extension orders rows lexicographically in the requested directions.
Each dominator precedes its descendants. Equal vectors share a layer and
retain all their IDs. If a point in layer k dominates a new row, transitivity
guarantees a dominator in every earlier layer. A binary search locates the
first layer without one. Only `skyline_layers` builds layers beyond the first.

With one or two criteria, all four functions take O(n log n) time for n
rows and bounded ID lengths. In two dimensions the last distinct point
added to each front has its best second coordinate, so testing that point
suffices. With d > 2 criteria a search can scan entire fronts, but it visits
each front at most once per point. Worst-case time reaches O(d n²) for
the supported range of d. Storage grows linearly with rows and ID bytes.

An AVL tree checks for duplicate IDs during the scan. Merge sorting row
indices keeps each dense-rank pass and the final output sort within
O(n log n) comparisons. Ranked methods still include dominated rows when
computing dense ranks. Minimax tracks only the worst rank. Leximin builds
descending profiles only for skyline rows.

See the [comparison with the previous implementation](benchmarks/results.md)
for full timings, validation and reproduction commands.

## Build and smoke test

Requirements:

- `sqlite3` CLI
- C compiler (`cc`)
- `just`

Commands:

```sh
just build
just test
```

For independent differential checks against a Python reference, run
`just reference` with Python 3 and a SQLite module supporting loadable
extensions. The shell tests expect a SQLite CLI with double-quoted
string literals disabled for missing-column diagnostics.

Extension artifact:

- `./sqlite_skyline.so`

Load manually in sqlite3:

```sql
.load ./sqlite_skyline.so
```

## Runnable examples

Run all examples:

```sh
just examples
```

Included scripts:

- `examples/01_basic_skyline.sql`
- `examples/02_layers.sql`
- `examples/03_join_back.sql`
- `examples/04_quoted_identifiers.sql`
- `examples/05_minimax_rank.sql`
- `examples/06_leximin_rank.sql`

Run one manually:

```sh
sqlite3 :memory: < examples/03_join_back.sql
```

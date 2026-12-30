#include <sqlite3ext.h>
SQLITE_EXTENSION_INIT1

#include "skyline_parse.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Keep the declared hidden columns for SQL compatibility. The filter
 * accepts at most 14 criteria plus the table and ID arguments. */
#define SKYLINE_MAX_CRITERIA 64
#define SKYLINE_FILTER_LIMIT 14
#define SKYLINE_ASC 1
#define SKYLINE_DESC -1

#define SKYLINE_VISIBLE_SKYLINE 1
#define SKYLINE_VISIBLE_LAYERS 2
#define SKYLINE_VISIBLE_RANKED 2

#define SKYLINE_MODE_SKYLINE 0
#define SKYLINE_MODE_LAYERS 1
#define SKYLINE_MODE_MINIMAX 2
#define SKYLINE_MODE_LEXIMIN 3

typedef struct SkylineIdKey SkylineIdKey;
typedef struct SkylineRow SkylineRow;
typedef struct SkylineVTab SkylineVTab;
typedef struct SkylineCursor SkylineCursor;
typedef struct SkylinePlan SkylinePlan;

struct SkylineIdKey {
    int type;
    sqlite3_int64 i;
    char *s;
};

struct SkylineRow {
    SkylineIdKey id;
    double metrics[SKYLINE_FILTER_LIMIT];
    int profile[SKYLINE_FILTER_LIMIT];
    int layer;
    int next;
    int child[2];
    int height;
};

struct SkylineVTab {
    sqlite3_vtab base;
    sqlite3 *db;
    int mode;
};

struct SkylineCursor {
    sqlite3_vtab_cursor base;
    SkylineVTab *vtab;

    char *table_name;
    char *id_column;
    SkylineCriterion criteria[SKYLINE_MAX_CRITERIA];
    int n_criteria;

    SkylineRow *rows;
    int n_rows;
    int capacity;

    int *out_idx;
    int n_out;
    int pos;
};

struct SkylinePlan {
    int argv_for_col[SKYLINE_VISIBLE_RANKED + 2 + SKYLINE_MAX_CRITERIA];
};

static int skyline_set_err_literal(SkylineVTab *v, const char *msg) {
    v->base.zErrMsg = sqlite3_mprintf("%s", msg);
    return SQLITE_ERROR;
}

static int skyline_set_err_fmt1(SkylineVTab *v, const char *fmt, const char *arg) {
    v->base.zErrMsg = sqlite3_mprintf(fmt, arg);
    return SQLITE_ERROR;
}

static int skyline_set_err_fmti(SkylineVTab *v, const char *fmt, int arg) {
    v->base.zErrMsg = sqlite3_mprintf(fmt, arg);
    return SQLITE_ERROR;
}

static char *skyline_strdup_n(const char *s, int n) {
    char *r;
    int i;
    r = (char *)malloc((size_t)n + 1u);
    if (!r) {
        return 0;
    }
    for (i = 0; i < n; ++i) {
        r[i] = s[i];
    }
    r[n] = '\0';
    return r;
}

static void skyline_free_criteria(SkylineCursor *c) {
    int i;
    for (i = 0; i < c->n_criteria; ++i) {
        free(c->criteria[i].name);
        c->criteria[i].name = 0;
    }
    c->n_criteria = 0;
}

static void skyline_free_rows(SkylineCursor *c) {
    int i;
    for (i = 0; i < c->n_rows; ++i) {
        if (c->rows[i].id.type == SQLITE_TEXT && c->rows[i].id.s) {
            free(c->rows[i].id.s);
        }
    }
    free(c->rows);
    c->rows = 0;
    c->n_rows = 0;
    c->capacity = 0;

    free(c->out_idx);
    c->out_idx = 0;
    c->n_out = 0;
}

static void skyline_reset_cursor(SkylineCursor *c) {
    free(c->table_name);
    c->table_name = 0;
    free(c->id_column);
    c->id_column = 0;
    skyline_free_criteria(c);
    skyline_free_rows(c);
    c->pos = 0;
}

static int skyline_id_cmp(const SkylineIdKey *a, const SkylineIdKey *b) {
    if (a->type == SQLITE_INTEGER) {
        if (a->i < b->i) {
            return -1;
        }
        if (a->i > b->i) {
            return 1;
        }
        return 0;
    }
    return strcmp(a->s, b->s);
}

static void skyline_append_quoted_ident(sqlite3_str *sb, const char *name) {
    int i;
    sqlite3_str_appendchar(sb, 1, '"');
    for (i = 0; name[i]; ++i) {
        if (name[i] == '"') {
            sqlite3_str_appendchar(sb, 2, '"');
        } else {
            sqlite3_str_appendchar(sb, 1, name[i]);
        }
    }
    sqlite3_str_appendchar(sb, 1, '"');
}

static int skyline_find_col(sqlite3_stmt *st, const char *name) {
    int i;
    int n;
    n = sqlite3_column_count(st);
    for (i = 0; i < n; ++i) {
        const char *cn;
        cn = sqlite3_column_name(st, i);
        if (cn && sqlite3_stricmp(cn, name) == 0) {
            return i;
        }
    }
    return -1;
}

static char *skyline_build_scan_sql(SkylineCursor *c) {
    sqlite3_str *sb;
    char *sql;
    int i;

    sb = sqlite3_str_new(c->vtab->db);
    if (!sb) {
        return 0;
    }

    sqlite3_str_appendf(sb, "SELECT ");
    skyline_append_quoted_ident(sb, c->id_column);
    for (i = 0; i < c->n_criteria; ++i) {
        sqlite3_str_appendf(sb, ",");
        skyline_append_quoted_ident(sb, c->criteria[i].name);
    }
    sqlite3_str_appendf(sb, " FROM ");
    skyline_append_quoted_ident(sb, c->table_name);

    sql = sqlite3_str_finish(sb);
    return sql;
}

static int skyline_prepare_scan_stmt(SkylineCursor *c, sqlite3_stmt **pst) {
    char *sql;
    int rc;

    *pst = 0;
    sql = skyline_build_scan_sql(c);
    if (!sql) {
        return SQLITE_NOMEM;
    }

    rc = sqlite3_prepare_v2(c->vtab->db, sql, -1, pst, 0);
    sqlite3_free(sql);
    if (rc != SQLITE_OK) {
        return skyline_set_err_fmt1(c->vtab, "query prepare failed: %s", sqlite3_errmsg(c->vtab->db));
    }

    return SQLITE_OK;
}

static int skyline_resolve_scan_columns(SkylineCursor *c, sqlite3_stmt *st, int *pid_col, int **pmetric_cols) {
    int id_col;
    int *metric_cols;
    int i;

    id_col = skyline_find_col(st, c->id_column);
    if (id_col < 0) {
        return skyline_set_err_fmt1(c->vtab, "id column not found: %s", c->id_column);
    }

    metric_cols = (int *)malloc((size_t)c->n_criteria * sizeof(int));
    if (!metric_cols && c->n_criteria > 0) {
        return SQLITE_NOMEM;
    }

    for (i = 0; i < c->n_criteria; ++i) {
        metric_cols[i] = skyline_find_col(st, c->criteria[i].name);
        if (metric_cols[i] < 0) {
            free(metric_cols);
            return skyline_set_err_fmt1(c->vtab, "criterion column not found: %s", c->criteria[i].name);
        }
    }

    *pid_col = id_col;
    *pmetric_cols = metric_cols;
    return SQLITE_OK;
}

static void skyline_free_partial_row(SkylineRow *r) {
    if (r->id.type == SQLITE_TEXT) {
        free(r->id.s);
        r->id.s = 0;
    }
}

static int skyline_read_id(SkylineCursor *c, sqlite3_stmt *st, int id_col, int *id_runtime_type, SkylineRow *r) {
    int id_type;

    id_type = sqlite3_column_type(st, id_col);
    if (id_type == SQLITE_NULL) {
        return skyline_set_err_literal(c->vtab, "id must not be NULL");
    }
    if (id_type != SQLITE_INTEGER && id_type != SQLITE_TEXT) {
        return skyline_set_err_literal(c->vtab, "id must be INTEGER or TEXT");
    }
    if (*id_runtime_type == 0) {
        *id_runtime_type = id_type;
    } else if (*id_runtime_type != id_type) {
        return skyline_set_err_literal(c->vtab, "mixed id storage classes are not allowed");
    }

    r->id.type = id_type;
    if (id_type == SQLITE_INTEGER) {
        r->id.i = sqlite3_column_int64(st, id_col);
    } else {
        const unsigned char *txt;
        int nbytes;
        txt = sqlite3_column_text(st, id_col);
        nbytes = sqlite3_column_bytes(st, id_col);
        r->id.s = skyline_strdup_n((const char *)txt, nbytes);
        if (!r->id.s) {
            return SQLITE_NOMEM;
        }
    }

    return SQLITE_OK;
}

static int skyline_read_metrics(SkylineCursor *c, sqlite3_stmt *st, int *metric_cols, SkylineRow *r) {
    int j;

    for (j = 0; j < c->n_criteria; ++j) {
        int t;
        t = sqlite3_column_type(st, metric_cols[j]);
        if (t == SQLITE_NULL) {
            return skyline_set_err_fmt1(c->vtab, "criterion value must not be NULL: %s", c->criteria[j].name);
        }
        if (t != SQLITE_INTEGER && t != SQLITE_FLOAT) {
            return skyline_set_err_fmt1(c->vtab, "criterion value must be INTEGER or REAL: %s", c->criteria[j].name);
        }
        /* Normalize once so every subsequent comparison minimizes. */
        r->metrics[j] = sqlite3_column_double(st, metric_cols[j]);
        if (c->criteria[j].direction == SKYLINE_DESC) {
            r->metrics[j] = -r->metrics[j];
        }
    }

    return SQLITE_OK;
}

/* AVL links use row indices so growing the buffer never invalidates them.
 * Keep duplicate detection online: stop scanning at the first invalid row. */
static int skyline_height(const SkylineRow *rows, int i) {
    return i < 0 ? 0 : rows[i].height;
}

static void skyline_update_height(SkylineRow *rows, int i) {
    int left;
    int right;
    left = skyline_height(rows, rows[i].child[0]);
    right = skyline_height(rows, rows[i].child[1]);
    rows[i].height = 1 + (left > right ? left : right);
}

static int skyline_promote(SkylineRow *rows, int root, int side) {
    int pivot;
    pivot = rows[root].child[side];
    rows[root].child[side] = rows[pivot].child[1 - side];
    rows[pivot].child[1 - side] = root;
    skyline_update_height(rows, root);
    skyline_update_height(rows, pivot);
    return pivot;
}

static int skyline_insert_id(SkylineRow *rows, int *root, int item) {
    int cmp;
    int side;
    int child;
    int i;
    i = *root;
    if (i < 0) {
        rows[item].child[0] = rows[item].child[1] = -1;
        rows[item].height = 1;
        *root = item;
        return 1;
    }
    cmp = skyline_id_cmp(&rows[item].id, &rows[i].id);
    side = cmp > 0;
    if (cmp == 0 || !skyline_insert_id(rows, &rows[i].child[side], item)) {
        return 0;
    }
    skyline_update_height(rows, i);
    child = rows[i].child[side];
    if (rows[child].height > skyline_height(rows, rows[i].child[1 - side]) + 1) {
        if (skyline_height(rows, rows[child].child[1 - side]) >
            skyline_height(rows, rows[child].child[side])) {
            rows[i].child[side] = skyline_promote(rows, child, 1 - side);
        }
        *root = skyline_promote(rows, i, side);
    }
    return 1;
}

static int skyline_append_row(SkylineCursor *c, const SkylineRow *r, int *root) {
    if (c->n_rows == c->capacity) {
        int capacity;
        SkylineRow *grown;
        if (c->capacity == INT_MAX) {
            return SQLITE_TOOBIG;
        }
        capacity = c->capacity > INT_MAX / 2 ? INT_MAX : c->capacity * 2;
        if (capacity == 0) {
            capacity = 32;
        }
        if ((size_t)capacity > (size_t)-1 / sizeof(SkylineRow)) {
            return SQLITE_TOOBIG;
        }
        grown = (SkylineRow *)realloc(c->rows, (size_t)capacity * sizeof(SkylineRow));
        if (!grown) {
            return SQLITE_NOMEM;
        }
        c->rows = grown;
        c->capacity = capacity;
    }
    c->rows[c->n_rows] = *r;
    if (!skyline_insert_id(c->rows, root, c->n_rows)) {
        return skyline_set_err_literal(c->vtab, "duplicate id encountered");
    }
    ++c->n_rows;
    return SQLITE_OK;
}

static int skyline_fail_load_rows(sqlite3_stmt *st, int *metric_cols, SkylineRow *row, int rc) {
    if (row) {
        skyline_free_partial_row(row);
    }
    free(metric_cols);
    sqlite3_finalize(st);
    return rc;
}

static int skyline_load_rows(SkylineCursor *c) {
    sqlite3_stmt *st;
    int rc;
    int id_col;
    int *metric_cols;
    int id_runtime_type;
    int root;

    rc = skyline_prepare_scan_stmt(c, &st);
    if (rc != SQLITE_OK) {
        return rc;
    }

    rc = skyline_resolve_scan_columns(c, st, &id_col, &metric_cols);
    if (rc != SQLITE_OK) {
        sqlite3_finalize(st);
        return rc;
    }

    root = -1;
    id_runtime_type = 0;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        SkylineRow r;

        memset(&r, 0, sizeof(r));

        rc = skyline_read_id(c, st, id_col, &id_runtime_type, &r);
        if (rc != SQLITE_OK) {
            return skyline_fail_load_rows(st, metric_cols, 0, rc);
        }

        rc = skyline_read_metrics(c, st, metric_cols, &r);
        if (rc != SQLITE_OK) {
            return skyline_fail_load_rows(st, metric_cols, &r, rc);
        }

        rc = skyline_append_row(c, &r, &root);
        if (rc != SQLITE_OK) {
            return skyline_fail_load_rows(st, metric_cols, &r, rc);
        }
    }

    free(metric_cols);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        return skyline_set_err_literal(c->vtab, "query execution failed");
    }

    return SQLITE_OK;
}

/* Nonnegative sort keys select a single metric for dense ranking. */
#define ORDER_VECTOR (-1)
#define ORDER_OUTPUT (-2)

static int skyline_vector_cmp(const SkylineRow *a, const SkylineRow *b, int d) {
    int j;
    for (j = 0; j < d; ++j) {
        if (a->metrics[j] < b->metrics[j]) {
            return -1;
        }
        if (a->metrics[j] > b->metrics[j]) {
            return 1;
        }
    }
    return 0;
}

static int skyline_compare(const SkylineCursor *c, int ia, int ib, int key) {
    const SkylineRow *a;
    const SkylineRow *b;
    int j;
    int count;
    a = &c->rows[ia];
    b = &c->rows[ib];
    if (key >= 0) {
        return (a->metrics[key] > b->metrics[key]) - (a->metrics[key] < b->metrics[key]);
    }
    if (key == ORDER_VECTOR) {
        return skyline_vector_cmp(a, b, c->n_criteria);
    }

    if (c->vtab->mode == SKYLINE_MODE_LAYERS) {
        if (a->layer != b->layer) {
            return a->layer < b->layer ? -1 : 1;
        }
    } else if (c->vtab->mode != SKYLINE_MODE_SKYLINE) {
        count = c->vtab->mode == SKYLINE_MODE_MINIMAX ? 1 : c->n_criteria;
        for (j = 0; j < count; ++j) {
            if (a->profile[j] != b->profile[j]) {
                return a->profile[j] < b->profile[j] ? -1 : 1;
            }
        }
    }
    return skyline_id_cmp(&a->id, &b->id);
}

/* C89 qsort has no context argument. Sort indices with cursor-local scratch. */
static void skyline_sort(const SkylineCursor *c, int *idx, int *tmp, int n, int key) {
    int mid;
    int i;
    int j;
    int k;
    if (n < 2) {
        return;
    }
    mid = n / 2;
    skyline_sort(c, idx, tmp, mid, key);
    skyline_sort(c, idx + mid, tmp, n - mid, key);
    if (skyline_compare(c, idx[mid - 1], idx[mid], key) <= 0) {
        return;
    }
    i = 0;
    j = mid;
    for (k = 0; k < n; ++k) {
        if (j == n || (i < mid && skyline_compare(c, idx[i], idx[j], key) <= 0)) {
            tmp[k] = idx[i++];
        } else {
            tmp[k] = idx[j++];
        }
    }
    memcpy(idx, tmp, (size_t)n * sizeof(int));
}

/* Earlier distinct vectors already win on at least one criterion and
 * cannot lose on the first. In two dimensions the most recent member
 * of a front has its smallest second coordinate, so only check the head. */
static int skyline_front_dominates(const SkylineCursor *c, int head, const SkylineRow *r) {
    int i;
    int j;
    if (c->n_criteria == 1) {
        return 1;
    }
    if (c->n_criteria == 2) {
        return c->rows[head].metrics[1] <= r->metrics[1];
    }
    for (i = head; i >= 0; i = c->rows[i].next) {
        for (j = 1; j < c->n_criteria; ++j) {
            if (c->rows[i].metrics[j] > r->metrics[j]) {
                break;
            }
        }
        if (j == c->n_criteria) {
            return 1;
        }
    }
    return 0;
}

/* Lexicographic order places every dominator before its descendants.
 * If front k dominates r, so does every earlier front by transitivity.
 * Find the first front that does not, keeping one link per distinct point.
 * Only layers needs to construct fronts beyond the first. */
static void skyline_assign_layers(SkylineCursor *c, int *heads) {
    int i;
    int fronts;
    int all;
    SkylineRow *prev;
    fronts = 0;
    prev = 0;
    all = c->vtab->mode == SKYLINE_MODE_LAYERS;
    for (i = 0; i < c->n_rows; ++i) {
        int idx;
        int lo;
        int hi;
        SkylineRow *r;
        idx = c->out_idx[i];
        r = &c->rows[idx];
        if (prev && skyline_vector_cmp(prev, r, c->n_criteria) == 0) {
            r->layer = prev->layer;
            continue;
        }
        prev = r;
        lo = 0;
        hi = fronts;
        while (lo < hi) {
            int mid;
            mid = lo + (hi - lo) / 2;
            if (skyline_front_dominates(c, heads[mid], r)) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        r->layer = lo + 1;
        if (all || lo == 0) {
            if (lo == fronts) {
                heads[fronts++] = -1;
            }
            r->next = heads[lo];
            heads[lo] = idx;
        }
    }
}

/* Dense ranks include dominated rows, even though only skyline rows
 * need a score. Minimax only needs the maximum. Leximin inserts each
 * rank into a short descending profile (at most 14 entries). */
static void skyline_rank(SkylineCursor *c, int *tmp) {
    int j;
    for (j = 0; j < c->n_criteria; ++j) {
        int i;
        int rank;
        double prev;
        rank = 0;
        prev = 0;
        skyline_sort(c, c->out_idx, tmp, c->n_rows, j);
        for (i = 0; i < c->n_rows; ++i) {
            SkylineRow *r;
            int k;
            r = &c->rows[c->out_idx[i]];
            if (i == 0 || r->metrics[j] != prev) {
                ++rank;
                prev = r->metrics[j];
            }
            if (r->layer != 1) {
                continue;
            }
            if (c->vtab->mode == SKYLINE_MODE_MINIMAX) {
                if (rank > r->profile[0]) {
                    r->profile[0] = rank;
                }
            } else {
                k = j;
                while (k > 0 && rank > r->profile[k - 1]) {
                    r->profile[k] = r->profile[k - 1];
                    --k;
                }
                r->profile[k] = rank;
            }
        }
    }
}

static int skyline_compute(SkylineCursor *c) {
    int i;
    int *tmp;
    if (c->n_rows == 0) {
        return SQLITE_OK;
    }
    c->out_idx = (int *)malloc((size_t)c->n_rows * sizeof(int));
    tmp = (int *)malloc((size_t)c->n_rows * sizeof(int));
    if (!c->out_idx || !tmp) {
        free(tmp);
        return SQLITE_NOMEM;
    }
    for (i = 0; i < c->n_rows; ++i) {
        c->out_idx[i] = i;
    }
    skyline_sort(c, c->out_idx, tmp, c->n_rows, ORDER_VECTOR);
    skyline_assign_layers(c, tmp);
    if (c->vtab->mode == SKYLINE_MODE_MINIMAX || c->vtab->mode == SKYLINE_MODE_LEXIMIN) {
        skyline_rank(c, tmp);
    }
    for (i = 0; i < c->n_rows; ++i) {
        if (c->vtab->mode == SKYLINE_MODE_LAYERS || c->rows[i].layer == 1) {
            c->out_idx[c->n_out++] = i;
        }
    }
    skyline_sort(c, c->out_idx, tmp, c->n_out, ORDER_OUTPUT);
    free(tmp);
    return SQLITE_OK;
}

static int skyCreateWithMode(sqlite3 *db, int mode, sqlite3_vtab **ppVtab) {
    SkylineVTab *v;
    int rc;
    sqlite3_str *sb;
    int i;

    v = (SkylineVTab *)sqlite3_malloc(sizeof(SkylineVTab));
    if (!v) {
        return SQLITE_NOMEM;
    }
    memset(v, 0, sizeof(*v));
    v->db = db;
    v->mode = mode;

    sb = sqlite3_str_new(db);
    if (!sb) {
        sqlite3_free(v);
        return SQLITE_NOMEM;
    }

    if (mode == SKYLINE_MODE_LAYERS) {
        sqlite3_str_appendf(sb, "CREATE TABLE x(id, layer, table_name HIDDEN, id_column HIDDEN");
    } else if (mode == SKYLINE_MODE_MINIMAX || mode == SKYLINE_MODE_LEXIMIN) {
        sqlite3_str_appendf(sb, "CREATE TABLE x(id, rank, table_name HIDDEN, id_column HIDDEN");
    } else {
        sqlite3_str_appendf(sb, "CREATE TABLE x(id, table_name HIDDEN, id_column HIDDEN");
    }

    for (i = 1; i <= SKYLINE_MAX_CRITERIA; ++i) {
        sqlite3_str_appendf(sb, ", c%d HIDDEN", i);
    }
    sqlite3_str_appendf(sb, ")");

    {
        char *decl;
        decl = sqlite3_str_finish(sb);
        if (!decl) {
            sqlite3_free(v);
            return SQLITE_NOMEM;
        }
        rc = sqlite3_declare_vtab(db, decl);
        sqlite3_free(decl);
    }

    if (rc != SQLITE_OK) {
        sqlite3_free(v);
        return rc;
    }

    *ppVtab = &v->base;
    return SQLITE_OK;
}

static int skyCreate(sqlite3 *db, void *pAux, int argc, const char *const *argv,
                     sqlite3_vtab **ppVtab, char **pzErr) {
    (void)pAux;
    (void)argc;
    (void)argv;
    (void)pzErr;
    return skyCreateWithMode(db, SKYLINE_MODE_SKYLINE, ppVtab);
}

static int skyLayersCreate(sqlite3 *db, void *pAux, int argc, const char *const *argv,
                           sqlite3_vtab **ppVtab, char **pzErr) {
    (void)pAux;
    (void)argc;
    (void)argv;
    (void)pzErr;
    return skyCreateWithMode(db, SKYLINE_MODE_LAYERS, ppVtab);
}

static int skyMinimaxCreate(sqlite3 *db, void *pAux, int argc, const char *const *argv,
                            sqlite3_vtab **ppVtab, char **pzErr) {
    (void)pAux;
    (void)argc;
    (void)argv;
    (void)pzErr;
    return skyCreateWithMode(db, SKYLINE_MODE_MINIMAX, ppVtab);
}

static int skyLeximinCreate(sqlite3 *db, void *pAux, int argc, const char *const *argv,
                            sqlite3_vtab **ppVtab, char **pzErr) {
    (void)pAux;
    (void)argc;
    (void)argv;
    (void)pzErr;
    return skyCreateWithMode(db, SKYLINE_MODE_LEXIMIN, ppVtab);
}

static int skyConnect(sqlite3 *db, void *pAux, int argc, const char *const *argv,
                      sqlite3_vtab **ppVtab, char **pzErr) {
    return skyCreate(db, pAux, argc, argv, ppVtab, pzErr);
}

static int skyLayersConnect(sqlite3 *db, void *pAux, int argc, const char *const *argv,
                            sqlite3_vtab **ppVtab, char **pzErr) {
    return skyLayersCreate(db, pAux, argc, argv, ppVtab, pzErr);
}

static int skyMinimaxConnect(sqlite3 *db, void *pAux, int argc, const char *const *argv,
                             sqlite3_vtab **ppVtab, char **pzErr) {
    return skyMinimaxCreate(db, pAux, argc, argv, ppVtab, pzErr);
}

static int skyLeximinConnect(sqlite3 *db, void *pAux, int argc, const char *const *argv,
                             sqlite3_vtab **ppVtab, char **pzErr) {
    return skyLeximinCreate(db, pAux, argc, argv, ppVtab, pzErr);
}

static int skyline_visible_cols_for_mode(int mode) {
    if (mode == SKYLINE_MODE_LAYERS) {
        return SKYLINE_VISIBLE_LAYERS;
    }
    if (mode == SKYLINE_MODE_MINIMAX || mode == SKYLINE_MODE_LEXIMIN) {
        return SKYLINE_VISIBLE_RANKED;
    }
    return SKYLINE_VISIBLE_SKYLINE;
}

static void skyline_plan_reset(SkylinePlan *plan) {
    int i;
    for (i = 0; i < SKYLINE_VISIBLE_LAYERS + 2 + SKYLINE_MAX_CRITERIA; ++i) {
        plan->argv_for_col[i] = 0;
    }
}

static void skyline_reset_constraint_usage(sqlite3_index_info *pIdxInfo) {
    int i;
    for (i = 0; i < pIdxInfo->nConstraint; ++i) {
        pIdxInfo->aConstraintUsage[i].argvIndex = 0;
        pIdxInfo->aConstraintUsage[i].omit = 0;
    }
}

static void skyline_collect_eq_constraints(sqlite3_index_info *pIdxInfo, SkylinePlan *plan,
                                       int idx_table, int idx_idcol, int idx_crit0,
                                       int *have_table, int *have_idcol) {
    int i;

    *have_table = 0;
    *have_idcol = 0;

    for (i = 0; i < pIdxInfo->nConstraint; ++i) {
        struct sqlite3_index_constraint *c;
        int col;
        c = &pIdxInfo->aConstraint[i];
        if (!c->usable || c->op != SQLITE_INDEX_CONSTRAINT_EQ) {
            continue;
        }
        col = c->iColumn;
        if (col >= idx_table && col < idx_crit0 + SKYLINE_MAX_CRITERIA) {
            plan->argv_for_col[col] = i + 1;
            if (col == idx_table) {
                *have_table = 1;
            } else if (col == idx_idcol) {
                *have_idcol = 1;
            }
        }
    }
}

static int skyline_count_contiguous_criteria(const SkylinePlan *plan, int idx_crit0) {
    int crit_count;

    crit_count = 0;
    while (crit_count < SKYLINE_MAX_CRITERIA) {
        int col;
        col = idx_crit0 + crit_count;
        if (plan->argv_for_col[col] == 0) {
            break;
        }
        crit_count = crit_count + 1;
    }

    return crit_count;
}

static int skyline_bind_constraint_usage(sqlite3_vtab *tab, sqlite3_index_info *pIdxInfo,
                                     const SkylinePlan *plan, int idx_table, int idx_crit0,
                                     int crit_count) {
    int i;
    int next_arg;

    next_arg = 1;
    for (i = idx_table; i < idx_crit0 + crit_count; ++i) {
        int cix;
        cix = plan->argv_for_col[i];
        if (cix == 0) {
            tab->zErrMsg = sqlite3_mprintf("criteria arguments must be contiguous from c1");
            return SQLITE_CONSTRAINT;
        }
        pIdxInfo->aConstraintUsage[cix - 1].argvIndex = next_arg;
        pIdxInfo->aConstraintUsage[cix - 1].omit = 1;
        next_arg = next_arg + 1;
    }

    return SQLITE_OK;
}

static int skyBestIndex(sqlite3_vtab *tab, sqlite3_index_info *pIdxInfo) {
    SkylinePlan plan;
    int have_table;
    int have_idcol;
    int crit_count;
    int visible_cols;
    int idx_table;
    int idx_idcol;
    int idx_crit0;
    int rc;
    SkylineVTab *v;

    v = (SkylineVTab *)tab;
    visible_cols = skyline_visible_cols_for_mode(v->mode);
    idx_table = visible_cols;
    idx_idcol = visible_cols + 1;
    idx_crit0 = visible_cols + 2;

    skyline_plan_reset(&plan);
    skyline_collect_eq_constraints(pIdxInfo, &plan, idx_table, idx_idcol, idx_crit0, &have_table, &have_idcol);

    if (!have_table || !have_idcol) {
        tab->zErrMsg = sqlite3_mprintf("skyline requires table name and id column");
        return SQLITE_CONSTRAINT;
    }

    crit_count = skyline_count_contiguous_criteria(&plan, idx_crit0);
    if (crit_count == 0) {
        tab->zErrMsg = sqlite3_mprintf("at least one criterion is required");
        return SQLITE_CONSTRAINT;
    }

    skyline_reset_constraint_usage(pIdxInfo);
    rc = skyline_bind_constraint_usage(tab, pIdxInfo, &plan, idx_table, idx_crit0, crit_count);
    if (rc != SQLITE_OK) {
        return rc;
    }

    pIdxInfo->idxNum = crit_count;
    pIdxInfo->estimatedCost = 1000000.0;
    return SQLITE_OK;
}

static int skyDisconnect(sqlite3_vtab *pVtab) {
    sqlite3_free(pVtab);
    return SQLITE_OK;
}

static int skyDestroy(sqlite3_vtab *pVtab) {
    sqlite3_free(pVtab);
    return SQLITE_OK;
}

static int skyOpen(sqlite3_vtab *pVtab, sqlite3_vtab_cursor **ppCursor) {
    SkylineCursor *c;
    c = (SkylineCursor *)sqlite3_malloc(sizeof(SkylineCursor));
    if (!c) {
        return SQLITE_NOMEM;
    }
    memset(c, 0, sizeof(*c));
    c->vtab = (SkylineVTab *)pVtab;
    *ppCursor = &c->base;
    return SQLITE_OK;
}

static int skyClose(sqlite3_vtab_cursor *cur) {
    SkylineCursor *c;
    c = (SkylineCursor *)cur;
    skyline_reset_cursor(c);
    sqlite3_free(c);
    return SQLITE_OK;
}

static int skyline_validate_filter_arity(SkylineCursor *c, int idxNum, int argc) {
    if (idxNum <= 0 || idxNum > SKYLINE_MAX_CRITERIA) {
        return skyline_set_err_literal(c->vtab, "invalid criteria count");
    }

    if (idxNum > SKYLINE_FILTER_LIMIT) {
        return skyline_set_err_fmti(c->vtab, "too many criteria for SQLite virtual-table argument passing (max %d)", SKYLINE_FILTER_LIMIT);
    }

    if (argc != idxNum + 2) {
        return skyline_set_err_literal(c->vtab, "invalid argument count");
    }

    return SQLITE_OK;
}

static int skyline_copy_filter_table_and_id(SkylineCursor *c, sqlite3_value **argv) {
    if (sqlite3_value_type(argv[0]) != SQLITE_TEXT || sqlite3_value_type(argv[1]) != SQLITE_TEXT) {
        return skyline_set_err_literal(c->vtab, "table name and id column must be TEXT");
    }

    c->table_name = skyline_strdup_n((const char *)sqlite3_value_text(argv[0]), sqlite3_value_bytes(argv[0]));
    if (!c->table_name) {
        return SQLITE_NOMEM;
    }

    c->id_column = skyline_strdup_n((const char *)sqlite3_value_text(argv[1]), sqlite3_value_bytes(argv[1]));
    if (!c->id_column) {
        return SQLITE_NOMEM;
    }

    return SQLITE_OK;
}

static int skyline_parse_filter_criteria(SkylineCursor *c, int idxNum, sqlite3_value **argv) {
    int i;
    int rc;
    char *err;

    err = 0;
    for (i = 0; i < idxNum; ++i) {
        const unsigned char *txt;
        if (sqlite3_value_type(argv[i + 2]) != SQLITE_TEXT) {
            return skyline_set_err_literal(c->vtab, "criterion argument must be TEXT");
        }
        txt = sqlite3_value_text(argv[i + 2]);
        rc = skyline_parse_criterion((const char *)txt, &c->criteria[c->n_criteria], &err);
        if (rc != SQLITE_OK) {
            c->vtab->base.zErrMsg = err ? err : sqlite3_mprintf("criterion parse failed");
            return SQLITE_ERROR;
        }
        c->n_criteria = c->n_criteria + 1;
    }

    return SQLITE_OK;
}

static int skyFilter(sqlite3_vtab_cursor *pVtabCursor, int idxNum, const char *idxStr,
                     int argc, sqlite3_value **argv) {
    SkylineCursor *c;
    int rc;
    (void)idxStr;

    c = (SkylineCursor *)pVtabCursor;
    skyline_reset_cursor(c);

    rc = skyline_validate_filter_arity(c, idxNum, argc);
    if (rc != SQLITE_OK) {
        return rc;
    }

    rc = skyline_copy_filter_table_and_id(c, argv);
    if (rc != SQLITE_OK) {
        return rc;
    }

    rc = skyline_parse_filter_criteria(c, idxNum, argv);
    if (rc != SQLITE_OK) {
        return rc;
    }

    rc = skyline_load_rows(c);
    if (rc != SQLITE_OK) {
        return rc;
    }

    rc = skyline_compute(c);
    if (rc != SQLITE_OK) {
        if (!c->vtab->base.zErrMsg) {
            return skyline_set_err_literal(c->vtab, "skyline computation failed");
        }
        return rc;
    }

    c->pos = 0;
    return SQLITE_OK;
}

static int skyNext(sqlite3_vtab_cursor *cur) {
    SkylineCursor *c;
    c = (SkylineCursor *)cur;
    c->pos = c->pos + 1;
    return SQLITE_OK;
}

static int skyEof(sqlite3_vtab_cursor *cur) {
    SkylineCursor *c;
    c = (SkylineCursor *)cur;
    return c->pos >= c->n_out;
}

static int skyColumn(sqlite3_vtab_cursor *cur, sqlite3_context *ctx, int iCol) {
    SkylineCursor *c;
    SkylineRow *r;
    c = (SkylineCursor *)cur;
    r = &c->rows[c->out_idx[c->pos]];

    if (iCol == 0) {
        if (r->id.type == SQLITE_INTEGER) {
            sqlite3_result_int64(ctx, r->id.i);
        } else {
            sqlite3_result_text(ctx, r->id.s, -1, SQLITE_TRANSIENT);
        }
        return SQLITE_OK;
    }

    if (c->vtab->mode == SKYLINE_MODE_LAYERS) {
        sqlite3_result_int(ctx, r->layer);
    } else if (c->vtab->mode == SKYLINE_MODE_MINIMAX || c->vtab->mode == SKYLINE_MODE_LEXIMIN) {
        sqlite3_result_int(ctx, c->pos + 1);
    } else {
        sqlite3_result_null(ctx);
    }
    return SQLITE_OK;
}

static int skyRowid(sqlite3_vtab_cursor *cur, sqlite_int64 *pRowid) {
    SkylineCursor *c;
    c = (SkylineCursor *)cur;
    *pRowid = (sqlite3_int64)c->pos + 1;
    return SQLITE_OK;
}

static sqlite3_module skyline_module = {
    0,
    0,
    skyConnect,
    skyBestIndex,
    skyDisconnect,
    skyDestroy,
    skyOpen,
    skyClose,
    skyFilter,
    skyNext,
    skyEof,
    skyColumn,
    skyRowid,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0
};

static sqlite3_module skyline_layers_module = {
    0,
    0,
    skyLayersConnect,
    skyBestIndex,
    skyDisconnect,
    skyDestroy,
    skyOpen,
    skyClose,
    skyFilter,
    skyNext,
    skyEof,
    skyColumn,
    skyRowid,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0
};

static sqlite3_module skyline_minimax_module = {
    0,
    0,
    skyMinimaxConnect,
    skyBestIndex,
    skyDisconnect,
    skyDestroy,
    skyOpen,
    skyClose,
    skyFilter,
    skyNext,
    skyEof,
    skyColumn,
    skyRowid,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0
};

static sqlite3_module skyline_leximin_module = {
    0,
    0,
    skyLeximinConnect,
    skyBestIndex,
    skyDisconnect,
    skyDestroy,
    skyOpen,
    skyClose,
    skyFilter,
    skyNext,
    skyEof,
    skyColumn,
    skyRowid,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0
};

#ifdef _WIN32
__declspec(dllexport)
#endif
int sqlite3_sqliteskyline_init(sqlite3 *db, char **pzErrMsg, const sqlite3_api_routines *pApi) {
    int rc;
    SQLITE_EXTENSION_INIT2(pApi);

    rc = sqlite3_create_module(db, "skyline", &skyline_module, 0);
    if (rc != SQLITE_OK) {
        return rc;
    }
    rc = sqlite3_create_module(db, "skyline_layers", &skyline_layers_module, 0);
    if (rc != SQLITE_OK) {
        return rc;
    }
    rc = sqlite3_create_module(db, "skyline_minimax_rank", &skyline_minimax_module, 0);
    if (rc != SQLITE_OK) {
        return rc;
    }
    rc = sqlite3_create_module(db, "skyline_leximin_rank", &skyline_leximin_module, 0);
    if (rc != SQLITE_OK) {
        return rc;
    }

    (void)pzErrMsg;
    return SQLITE_OK;
}

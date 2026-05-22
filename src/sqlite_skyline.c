#include <sqlite3ext.h>
SQLITE_EXTENSION_INIT1

#include "skyline_parse.h"

#include <stdlib.h>
#include <string.h>

#define SKYLINE_MAX_CRITERIA 64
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
    double metrics[SKYLINE_MAX_CRITERIA];
    int dense_ranks[SKYLINE_MAX_CRITERIA];
    int worst_rank;
    int profile[SKYLINE_MAX_CRITERIA];
    int layer;
    int mark;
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

    int *out_idx;
    int *out_rank;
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

    free(c->out_idx);
    c->out_idx = 0;
    free(c->out_rank);
    c->out_rank = 0;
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

static int skyline_id_eq(const SkylineIdKey *a, const SkylineIdKey *b) {
    if (a->type != b->type) {
        return 0;
    }
    if (a->type == SQLITE_INTEGER) {
        return a->i == b->i;
    }
    return strcmp(a->s, b->s) == 0;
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
        r->metrics[j] = sqlite3_column_double(st, metric_cols[j]);
    }

    return SQLITE_OK;
}

static int skyline_check_duplicate_id(SkylineCursor *c, const SkylineRow *r) {
    int k;

    for (k = 0; k < c->n_rows; ++k) {
        if (skyline_id_eq(&c->rows[k].id, &r->id)) {
            return skyline_set_err_literal(c->vtab, "duplicate id encountered");
        }
    }

    return SQLITE_OK;
}

static int skyline_append_row(SkylineCursor *c, const SkylineRow *r) {
    SkylineRow *grown;

    grown = (SkylineRow *)realloc(c->rows, (size_t)(c->n_rows + 1) * sizeof(SkylineRow));
    if (!grown) {
        return SQLITE_NOMEM;
    }
    c->rows = grown;
    c->rows[c->n_rows] = *r;
    c->n_rows = c->n_rows + 1;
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

    rc = skyline_prepare_scan_stmt(c, &st);
    if (rc != SQLITE_OK) {
        return rc;
    }

    rc = skyline_resolve_scan_columns(c, st, &id_col, &metric_cols);
    if (rc != SQLITE_OK) {
        sqlite3_finalize(st);
        return rc;
    }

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

        rc = skyline_check_duplicate_id(c, &r);
        if (rc != SQLITE_OK) {
            return skyline_fail_load_rows(st, metric_cols, &r, rc);
        }

        rc = skyline_append_row(c, &r);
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

static int skyline_better(double a, double b, int dir) {
    if (dir == SKYLINE_ASC) {
        return a < b;
    }
    return a > b;
}

static int skyline_worse(double a, double b, int dir) {
    if (dir == SKYLINE_ASC) {
        return a > b;
    }
    return a < b;
}

static int skyline_dominates(const SkylineCursor *c, int ia, int ib) {
    int j;
    int strict;
    strict = 0;
    for (j = 0; j < c->n_criteria; ++j) {
        double a;
        double b;
        int dir;
        a = c->rows[ia].metrics[j];
        b = c->rows[ib].metrics[j];
        dir = c->criteria[j].direction;
        if (skyline_worse(a, b, dir)) {
            return 0;
        }
        if (skyline_better(a, b, dir)) {
            strict = 1;
        }
    }
    return strict;
}

static void skyline_sort_skyline(SkylineCursor *c) {
    int i;
    int j;
    for (i = 0; i < c->n_out; ++i) {
        for (j = i + 1; j < c->n_out; ++j) {
            SkylineRow *a;
            SkylineRow *b;
            a = &c->rows[c->out_idx[i]];
            b = &c->rows[c->out_idx[j]];
            if (skyline_id_cmp(&a->id, &b->id) > 0) {
                int t;
                t = c->out_idx[i];
                c->out_idx[i] = c->out_idx[j];
                c->out_idx[j] = t;
            }
        }
    }
}

static void skyline_sort_layers(SkylineCursor *c) {
    int i;
    int j;
    for (i = 0; i < c->n_out; ++i) {
        for (j = i + 1; j < c->n_out; ++j) {
            SkylineRow *a;
            SkylineRow *b;
            int swap;
            a = &c->rows[c->out_idx[i]];
            b = &c->rows[c->out_idx[j]];
            swap = 0;
            if (a->layer > b->layer) {
                swap = 1;
            } else if (a->layer == b->layer && skyline_id_cmp(&a->id, &b->id) > 0) {
                swap = 1;
            }
            if (swap) {
                int t;
                t = c->out_idx[i];
                c->out_idx[i] = c->out_idx[j];
                c->out_idx[j] = t;
            }
        }
    }
}

static void skyline_fill_skyline_out(SkylineCursor *c) {
    int i;
    int j;
    c->n_out = 0;
    for (i = 0; i < c->n_rows; ++i) {
        int dominated;
        dominated = 0;
        for (j = 0; j < c->n_rows; ++j) {
            if (i != j && skyline_dominates(c, j, i)) {
                dominated = 1;
                break;
            }
        }
        if (!dominated) {
            c->out_idx[c->n_out] = i;
            c->n_out = c->n_out + 1;
        }
    }
}

static int skyline_metric_cmp(const SkylineCursor *c, int ia, int ib, int crit) {
    double a;
    double b;
    int dir;
    a = c->rows[ia].metrics[crit];
    b = c->rows[ib].metrics[crit];
    dir = c->criteria[crit].direction;
    if (a < b) {
        return dir == SKYLINE_ASC ? -1 : 1;
    }
    if (a > b) {
        return dir == SKYLINE_ASC ? 1 : -1;
    }
    return skyline_id_cmp(&c->rows[ia].id, &c->rows[ib].id);
}

static void skyline_sort_rows_for_criterion(const SkylineCursor *c, int *idx, int n, int crit) {
    int i;
    int j;
    for (i = 0; i < n; ++i) {
        for (j = i + 1; j < n; ++j) {
            if (skyline_metric_cmp(c, idx[i], idx[j], crit) > 0) {
                int t;
                t = idx[i];
                idx[i] = idx[j];
                idx[j] = t;
            }
        }
    }
}

static int skyline_metric_equal(const SkylineCursor *c, int ia, int ib, int crit) {
    double a;
    double b;
    (void)c;
    a = c->rows[ia].metrics[crit];
    b = c->rows[ib].metrics[crit];
    return a == b;
}

static int skyline_compute_dense_ranks(SkylineCursor *c) {
    int *idx;
    int j;

    idx = (int *)malloc((size_t)c->n_rows * sizeof(int));
    if (!idx && c->n_rows > 0) {
        return SQLITE_NOMEM;
    }

    for (j = 0; j < c->n_criteria; ++j) {
        int i;
        int rank;
        for (i = 0; i < c->n_rows; ++i) {
            idx[i] = i;
        }
        skyline_sort_rows_for_criterion(c, idx, c->n_rows, j);

        rank = 1;
        for (i = 0; i < c->n_rows; ++i) {
            if (i > 0 && !skyline_metric_equal(c, idx[i], idx[i - 1], j)) {
                rank = rank + 1;
            }
            c->rows[idx[i]].dense_ranks[j] = rank;
        }
    }

    free(idx);
    return SQLITE_OK;
}

static void skyline_build_worst_and_profile(SkylineCursor *c, int row_idx) {
    int j;
    int worst;

    worst = 0;
    for (j = 0; j < c->n_criteria; ++j) {
        int r;
        r = c->rows[row_idx].dense_ranks[j];
        c->rows[row_idx].profile[j] = r;
        if (r > worst) {
            worst = r;
        }
    }
    c->rows[row_idx].worst_rank = worst;

    for (j = 0; j < c->n_criteria; ++j) {
        int k;
        for (k = j + 1; k < c->n_criteria; ++k) {
            if (c->rows[row_idx].profile[j] < c->rows[row_idx].profile[k]) {
                int t;
                t = c->rows[row_idx].profile[j];
                c->rows[row_idx].profile[j] = c->rows[row_idx].profile[k];
                c->rows[row_idx].profile[k] = t;
            }
        }
    }
}

static int skyline_cmp_minimax(const SkylineCursor *c, int ia, int ib) {
    SkylineRow *a;
    SkylineRow *b;
    a = &c->rows[ia];
    b = &c->rows[ib];
    if (a->worst_rank < b->worst_rank) {
        return -1;
    }
    if (a->worst_rank > b->worst_rank) {
        return 1;
    }
    return skyline_id_cmp(&a->id, &b->id);
}

static int skyline_cmp_leximin(const SkylineCursor *c, int ia, int ib) {
    int j;
    SkylineRow *a;
    SkylineRow *b;
    a = &c->rows[ia];
    b = &c->rows[ib];
    for (j = 0; j < c->n_criteria; ++j) {
        if (a->profile[j] < b->profile[j]) {
            return -1;
        }
        if (a->profile[j] > b->profile[j]) {
            return 1;
        }
    }
    return skyline_id_cmp(&a->id, &b->id);
}

static void skyline_sort_ranked(SkylineCursor *c, int mode) {
    int i;
    int j;
    for (i = 0; i < c->n_out; ++i) {
        for (j = i + 1; j < c->n_out; ++j) {
            int swap;
            swap = 0;
            if (mode == SKYLINE_MODE_MINIMAX) {
                if (skyline_cmp_minimax(c, c->out_idx[i], c->out_idx[j]) > 0) {
                    swap = 1;
                }
            } else {
                if (skyline_cmp_leximin(c, c->out_idx[i], c->out_idx[j]) > 0) {
                    swap = 1;
                }
            }
            if (swap) {
                int t;
                t = c->out_idx[i];
                c->out_idx[i] = c->out_idx[j];
                c->out_idx[j] = t;
            }
        }
    }
}

static int skyline_compute_mode_skyline(SkylineCursor *c) {
    skyline_fill_skyline_out(c);
    skyline_sort_skyline(c);
    return SQLITE_OK;
}

static int skyline_compute_layers_mark_pass(SkylineCursor *c) {
    int i;
    int j;
    int assigned;

    assigned = 0;
    for (i = 0; i < c->n_rows; ++i) {
        int dominated;
        if (c->rows[i].layer != 0) {
            continue;
        }
        dominated = 0;
        for (j = 0; j < c->n_rows; ++j) {
            if (i == j || c->rows[j].layer != 0) {
                continue;
            }
            if (skyline_dominates(c, j, i)) {
                dominated = 1;
                break;
            }
        }
        if (!dominated) {
            c->rows[i].mark = 1;
        }
    }

    return assigned;
}

static int skyline_compute_layers_assign_pass(SkylineCursor *c, int layer, int *remaining) {
    int i;
    int assigned;

    assigned = 0;
    for (i = 0; i < c->n_rows; ++i) {
        if (c->rows[i].layer == 0 && c->rows[i].mark == 1) {
            c->rows[i].layer = layer;
            c->rows[i].mark = 0;
            *remaining = *remaining - 1;
            assigned = assigned + 1;
        }
    }

    return assigned;
}

static int skyline_compute_mode_layers(SkylineCursor *c) {
    int i;
    int remaining;
    int layer;

    for (i = 0; i < c->n_rows; ++i) {
        c->rows[i].layer = 0;
        c->rows[i].mark = 0;
    }

    remaining = c->n_rows;
    layer = 1;

    while (remaining > 0) {
        int assigned;

        (void)skyline_compute_layers_mark_pass(c);
        assigned = skyline_compute_layers_assign_pass(c, layer, &remaining);
        if (assigned == 0) {
            return SQLITE_ERROR;
        }
        layer = layer + 1;
    }

    c->n_out = c->n_rows;
    for (i = 0; i < c->n_rows; ++i) {
        c->out_idx[i] = i;
    }
    skyline_sort_layers(c);
    return SQLITE_OK;
}

static int skyline_compute_mode_ranked(SkylineCursor *c) {
    int rc;
    int i;

    rc = skyline_compute_dense_ranks(c);
    if (rc != SQLITE_OK) {
        return rc;
    }

    skyline_fill_skyline_out(c);

    for (i = 0; i < c->n_out; ++i) {
        skyline_build_worst_and_profile(c, c->out_idx[i]);
    }

    skyline_sort_ranked(c, c->vtab->mode);

    c->out_rank = (int *)malloc((size_t)c->n_out * sizeof(int));
    if (!c->out_rank && c->n_out > 0) {
        return SQLITE_NOMEM;
    }
    for (i = 0; i < c->n_out; ++i) {
        c->out_rank[i] = i + 1;
    }

    return SQLITE_OK;
}

static int skyline_compute(SkylineCursor *c) {
    c->out_idx = (int *)malloc((size_t)c->n_rows * sizeof(int));
    if (!c->out_idx && c->n_rows > 0) {
        return SQLITE_NOMEM;
    }

    if (c->vtab->mode == SKYLINE_MODE_SKYLINE) {
        return skyline_compute_mode_skyline(c);
    }
    if (c->vtab->mode == SKYLINE_MODE_LAYERS) {
        return skyline_compute_mode_layers(c);
    }
    if (c->vtab->mode == SKYLINE_MODE_MINIMAX || c->vtab->mode == SKYLINE_MODE_LEXIMIN) {
        return skyline_compute_mode_ranked(c);
    }

    return SQLITE_ERROR;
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
    int max_criteria_by_argv;

    max_criteria_by_argv = 14;

    if (idxNum <= 0 || idxNum > SKYLINE_MAX_CRITERIA) {
        return skyline_set_err_literal(c->vtab, "invalid criteria count");
    }

    if (idxNum > max_criteria_by_argv) {
        return skyline_set_err_fmti(c->vtab, "too many criteria for SQLite virtual-table argument passing (max %d)", max_criteria_by_argv);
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
        sqlite3_result_int(ctx, c->out_rank[c->pos]);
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

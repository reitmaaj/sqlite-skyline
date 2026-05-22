#include "skyline_parse.h"

#include <sqlite3ext.h>
SQLITE_EXTENSION_INIT3

#include <ctype.h>
#include <stdlib.h>

#define SKYLINE_ASC 1
#define SKYLINE_DESC -1


static void skyline_skip_ws(const char *s, int *p) {
    while (s[*p] && isspace((unsigned char)s[*p])) {
        *p = *p + 1;
    }
}

static int skyline_is_ident_char(int ch) {
    return isalnum(ch) || ch == '_';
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

static int skyline_eq_token_ci(const char *s, int n, const char *tok) {
    int i;
    for (i = 0; i < n; ++i) {
        if (!tok[i]) {
            return 0;
        }
        if (toupper((unsigned char)s[i]) != tok[i]) {
            return 0;
        }
    }
    return tok[n] == '\0';
}

static int skyline_parse_identifier(const char *s, int *p, char **out_name) {
    int i;
    int start;

    i = *p;
    if (s[i] == '"') {
        ++i;
        start = i;
        while (s[i] && s[i] != '"') {
            ++i;
        }
        if (s[i] != '"') {
            return SQLITE_ERROR;
        }
        *out_name = skyline_strdup_n(s + start, i - start);
        if (!*out_name) {
            return SQLITE_NOMEM;
        }
        *p = i + 1;
        return SQLITE_OK;
    }

    if (!(isalpha((unsigned char)s[i]) || s[i] == '_')) {
        return SQLITE_ERROR;
    }
    start = i;
    ++i;
    while (s[i] && skyline_is_ident_char((unsigned char)s[i])) {
        ++i;
    }
    *out_name = skyline_strdup_n(s + start, i - start);
    if (!*out_name) {
        return SQLITE_NOMEM;
    }
    *p = i;
    return SQLITE_OK;
}

int skyline_parse_criterion(const char *text, SkylineCriterion *out, char **err) {
    int p;
    int rc;
    int start;
    int len;

    out->name = 0;
    out->direction = SKYLINE_ASC;

    p = 0;
    skyline_skip_ws(text, &p);
    rc = skyline_parse_identifier(text, &p, &out->name);
    if (rc != SQLITE_OK) {
        *err = sqlite3_mprintf("invalid criterion identifier in '%q'", text);
        return SQLITE_ERROR;
    }

    skyline_skip_ws(text, &p);
    if (!text[p]) {
        return SQLITE_OK;
    }

    start = p;
    while (text[p] && !isspace((unsigned char)text[p])) {
        ++p;
    }
    len = p - start;

    if (skyline_eq_token_ci(text + start, len, "ASC")) {
        out->direction = SKYLINE_ASC;
    } else if (skyline_eq_token_ci(text + start, len, "DESC")) {
        out->direction = SKYLINE_DESC;
    } else {
        *err = sqlite3_mprintf("invalid criterion direction in '%q'", text);
        return SQLITE_ERROR;
    }

    skyline_skip_ws(text, &p);
    if (text[p]) {
        *err = sqlite3_mprintf("trailing tokens in criterion '%q'", text);
        return SQLITE_ERROR;
    }

    return SQLITE_OK;
}

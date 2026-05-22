#ifndef SKYLINE_PARSE_H
#define SKYLINE_PARSE_H

#include <sqlite3.h>

typedef struct SkylineCriterion SkylineCriterion;

struct SkylineCriterion {
    char *name;
    int direction;
};

int skyline_parse_criterion(const char *text, SkylineCriterion *out, char **err);

#endif

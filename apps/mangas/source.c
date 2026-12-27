#include "source.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fetch.h"

const char *direction_names[DIRECTIONS] = {
    [DIRECTION_VERTICAL] = "Vertical",
    [DIRECTION_HORIZONTAL] = "Horizontal",
};

const struct source *sources[SOURCES] = {&source_local, &source_mangadex, &source_suwayomi};

const struct source *source_find(const char *id) {
    for (int i = 0; i < SOURCES; i++) {
        if (!strcmp(sources[i]->id, id)) return sources[i];
    }
    return strcmp(id, "file") ? NULL : &source_file;
}

_Thread_local char source_error[256];

void source_fail(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(source_error, sizeof source_error, format, args);
    va_end(args);
}

void chapters_free(struct chapters *c) {
    free(c->items);
    c->items = NULL;
    c->count = 0;
}

void pages_free(struct pages *p) {
    fetch_release(p);
    free(p->items);
    p->items = NULL;
    p->count = 0;
    p->zip[0] = 0;
}

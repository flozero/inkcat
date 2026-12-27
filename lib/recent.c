#include "recent.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "json_file.h"
#include "paths.h"

static struct recent saved; // la dernière écrite

static char *file_path(char *out, size_t size, const char *app) {
    char dir[512];
    snprintf(out, size, "%s/recent.json", path_data(dir, sizeof dir, app));
    return out;
}

void recent_save(const char *app, const struct recent *r) {
    if (!strcmp(r->title, saved.title) && !strcmp(r->detail, saved.detail) && !strcmp(r->cover, saved.cover)) return;
    saved = *r;
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "title", r->title);
    cJSON_AddStringToObject(root, "detail", r->detail);
    cJSON_AddStringToObject(root, "cover", r->cover);
    cJSON_AddNumberToObject(root, "when", (double)r->when);
    char path[600];
    json_write(file_path(path, sizeof path, app), root);
}

void recent_forget(const char *app) {
    char path[600];
    memset(&saved, 0, sizeof saved);
    unlink(file_path(path, sizeof path, app));
}

int recent_load(const char *app, struct recent *r) {
    char path[600];
    cJSON *root = json_read(file_path(path, sizeof path, app));
    snprintf(r->title, sizeof r->title, "%s", json_text(root, "title"));
    snprintf(r->detail, sizeof r->detail, "%s", json_text(root, "detail"));
    snprintf(r->cover, sizeof r->cover, "%s", json_text(root, "cover"));
    r->when = (long)json_number(root, "when");
    cJSON_Delete(root);
    return r->title[0] != 0;
}

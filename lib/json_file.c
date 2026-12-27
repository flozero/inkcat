#include "json_file.h"

#include <stdio.h>
#include <stdlib.h>

char *file_read(const char *path, size_t *length) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *data = size >= 0 ? malloc(size + 1) : NULL;
    if (data && fread(data, 1, size, f) != (size_t)size) {
        free(data);
        data = NULL;
    }
    fclose(f);
    if (!data) return NULL;
    data[size] = 0;
    *length = size;
    return data;
}

char *file_read_all(const char *path) {
    size_t size;
    return file_read(path, &size);
}

cJSON *json_read(const char *path) {
    char *data = file_read_all(path);
    if (!data) return NULL;
    cJSON *root = cJSON_Parse(data);
    free(data);
    return root;
}

int json_write(const char *path, cJSON *root) {
    char partial[1024];
    snprintf(partial, sizeof partial, "%s.part", path);
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    FILE *f = text ? fopen(partial, "w") : NULL;
    int ok = f && fputs(text, f) >= 0;
    if (f) ok &= fclose(f) == 0;
    free(text);
    return ok ? rename(partial, path) : -1;
}

const char *json_text(const cJSON *object, const char *name) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsString(item) ? item->valuestring : "";
}

double json_number(const cJSON *object, const char *name) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsNumber(item) ? item->valuedouble : 0;
}

#include "settings.h"

#include <stdio.h>
#include <stdlib.h>

#include "paths.h"
#include "json_file.h"

char *settings_path(char *out, int size) {
    char folder[512];
    path_data(folder, sizeof folder, "system");
    snprintf(out, size, "%s/settings.json", folder);
    return out;
}

cJSON *settings_read(void) {
    char path[600];
    return json_read(settings_path(path, sizeof path));
}

// Remplace la valeur de key et écrit le fichier (les autres réglages restent).
static void set(const char *key, cJSON *value) {
    cJSON *json = settings_read();
    if (!cJSON_IsObject(json)) cJSON_Delete(json), json = cJSON_CreateObject();
    cJSON_DeleteItemFromObject(json, key);
    cJSON_AddItemToObject(json, key, value);
    char *out = cJSON_Print(json);
    cJSON_Delete(json);
    char path[600];
    FILE *f = fopen(settings_path(path, sizeof path), "wb");
    if (f && out) fputs(out, f);
    if (f) fclose(f);
    free(out);
}

void settings_set_bool(const char *key, int on) {
    set(key, cJSON_CreateBool(on));
}

void settings_set_number(const char *key, int value) {
    set(key, cJSON_CreateNumber(value));
}

void settings_set_string(const char *key, const char *value) {
    set(key, cJSON_CreateString(value));
}

int app_hidden(const char *program) {
    char key[64];
    snprintf(key, sizeof key, "hide_%s", program);
    cJSON *json = settings_read();
    int hidden = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, key));
    cJSON_Delete(json);
    return hidden;
}

void app_hide(const char *program, int hidden) {
    char key[64];
    snprintf(key, sizeof key, "hide_%s", program);
    settings_set_bool(key, hidden);
}

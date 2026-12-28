#include "sleep_image.h"

#include <stdio.h>
#include <string.h>

#include "image.h"
#include "paths.h"
#include "settings.h"

#define PIXELS_MOST (24 * 1000 * 1000) // 72 Mo une fois décodée

char *sleep_image_folder(char *out, size_t size) {
    if (!strncmp(path_root(), "/mnt/onboard/", 13)) snprintf(out, size, "/mnt/onboard/Sleep");
    else snprintf(out, size, "%s/onboard/Sleep", path_root()); // sur le PC, comme ereader_root (apps/files)
    return out;
}

char *sleep_image_name(char *out, size_t size) {
    cJSON *json = settings_read();
    const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "sleep_image"));
    snprintf(out, size, "%s", name && !strchr(name, '/') ? name : "");
    cJSON_Delete(json);
    return out;
}

int sleep_image_ok(const char *path) {
    int width, height;
    return image_size(path, &width, &height) && width > 0 && height > 0 && (long long)width * height <= PIXELS_MOST;
}

int sleep_image_path(char *out, size_t size) {
    char name[256], folder[600];
    if (!sleep_image_name(name, sizeof name)[0]) return 0;
    snprintf(out, size, "%s/%s", sleep_image_folder(folder, sizeof folder), name);
    return sleep_image_ok(out);
}

void sleep_image_choose(const char *name) {
    settings_set_string("sleep_image", name);
}

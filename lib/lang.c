#include "lang.h"

#include <stdio.h>
#include <string.h>

#include "french.h"
#include "settings.h"

static int french_on = -1; // -1 : pas encore lu

int lang_french(void) {
    if (french_on < 0) {
        cJSON *json = settings_read();
        const char *language = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "language"));
        french_on = language && !strcmp(language, "fr");
        cJSON_Delete(json);
    }
    return french_on;
}

void lang_set_french(int on) {
    french_on = on;
    settings_set_string("language", on ? "fr" : "en");
}

const char *tr(const char *english) {
    if (lang_french()) {
        for (const struct translation *t = french; t->english; t++) {
            if (!strcmp(t->english, english)) return t->french;
        }
        if (english[0]) fprintf(stderr, "sans traduction : %s\n", english);
    }
    const char *bar = strchr(english, '|');
    return bar ? bar + 1 : english;
}

const char *tr_count(int n, const char *one, const char *many) {
    return tr(n == 1 || (n == 0 && lang_french()) ? one : many);
}
